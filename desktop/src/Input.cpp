#include "Input.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "InputInternal.h"

namespace Frontend
{

InputPart Key(SDL_Keycode key) { return {InputPart::Kind::Key, (int)key, 0}; }
InputPart Button(SDL_GameControllerButton button) { return {InputPart::Kind::Button, (int)button, 0}; }
InputPart Axis(SDL_GameControllerAxis axis, int dir) { return {InputPart::Kind::Axis, (int)axis, dir}; }
Binding One(InputPart part) { return Binding {{part}}; }
Binding Two(InputPart a, InputPart b) { return Binding {{a, b}}; }

// Ctrl, Alt and Win are the same on both sides; the shifts stay apart (Right Shift is Select).
SDL_Keycode NormalizeKey(SDL_Keycode key)
{
    switch (key)
    {
    case SDLK_RCTRL: return SDLK_LCTRL;
    case SDLK_RALT: return SDLK_LALT;
    case SDLK_RGUI: return SDLK_LGUI;
    default: return key;
    }
}

bool IsNintendo(SDL_GameControllerType type)
{
    switch (type)
    {
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return true;
    default:
        return false;
    }
}

bool IsSony(SDL_GameControllerType type)
{
    return type == SDL_CONTROLLER_TYPE_PS3 || type == SDL_CONTROLLER_TYPE_PS4 || type == SDL_CONTROLLER_TYPE_PS5;
}

namespace
{

// a stick counts as pushed one way past this (of 32767), a trigger as pulled past the other
constexpr int kStickThreshold = 16000;
constexpr int kTriggerThreshold = 8000;
// the touch cursor: the right stick's dead zone (of 1), its top speed in DS pixels a second, and how long it stays after it stops
constexpr float kCursorDeadZone = 0.22f;
constexpr float kCursorSpeed = 360.f;
constexpr int kCursorShowMs = 3000;

bool IsTrigger(int axis) { return axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT; }

}

// ---- the controllers

namespace
{

int VirtualRumble(void* userdata, Uint16 low, Uint16 high)
{
    printf("virtual pad: rumble %u %u\n", low, high);
    fflush(stdout);
    return 0;
}

}

bool Input::AttachVirtualPad(const std::string& type)
{
    SDL_VirtualJoystickDesc desc;
    SDL_zero(desc);
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = SDL_CONTROLLER_AXIS_MAX;
    desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
    desc.Rumble = VirtualRumble;
    // the ids of a real pad of each kind, which SDL_GameControllerGetType reads
    if (type == "generic")
    {
        // a joystick SDL has no mapping for (not a game controller), as some pads are without gamecontrollerdb.txt
        desc.type = SDL_JOYSTICK_TYPE_UNKNOWN;
        desc.vendor_id = 0x1209;
        desc.product_id = 0x0001;
        desc.name = "Virtual generic joystick";
    }
    else if (type == "switch")
    {
        desc.vendor_id = 0x057e;
        desc.product_id = 0x2009;
        desc.name = "Virtual Switch Pro Controller";
    }
    else if (type == "ps")
    {
        desc.vendor_id = 0x054c;
        desc.product_id = 0x09cc;
        desc.name = "Virtual DualShock 4";
    }
    else
    {
        desc.vendor_id = 0x045e;
        desc.product_id = 0x02ea;
        desc.name = "Virtual Xbox Controller";
    }
    VirtualIndex = SDL_JoystickAttachVirtualEx(&desc);
    if (VirtualIndex < 0)
    {
        fprintf(stderr, "can't attach the virtual pad: %s\n", SDL_GetError());
        return false;
    }
    printf("virtual pad: %s attached\n", desc.name);
    return true;
}

bool Input::SetVirtualButton(int button, bool down)
{
    for (const Pad& pad : OpenPads)
    {
        if (pad.Virtual)
            return SDL_JoystickSetVirtualButton(SDL_GameControllerGetJoystick(pad.Controller), button, down ? SDL_PRESSED : SDL_RELEASED) == 0;
    }
    return false;
}

bool Input::SetVirtualAxis(int axis, int value)
{
    for (const Pad& pad : OpenPads)
    {
        if (pad.Virtual)
        {
            // a virtual pad's triggers are full-range axes (-32768 at rest) in SDL's mapping, where the game controller's are 0 to 32767
            int raw = IsTrigger(axis) ? std::clamp(value, 0, 32767) * 2 - 32768 : std::clamp(value, -32768, 32767);
            return SDL_JoystickSetVirtualAxis(SDL_GameControllerGetJoystick(pad.Controller), axis, (Sint16)std::clamp(raw, -32768, 32767)) == 0;
        }
    }
    return false;
}

bool Input::DescribeJoystick(int deviceIndex, std::string& name)
{
    const char* n = SDL_JoystickNameForIndex(deviceIndex);
    name = n ? n : "A controller";
    bool controller = SDL_IsGameController(deviceIndex);
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(deviceIndex);
    if (Described.insert(id).second)
    {
        char guid[64];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(deviceIndex), guid, sizeof(guid));
        const char* path = SDL_JoystickPathForIndex(deviceIndex);
        printf("joystick %d: %s, GUID %s, USB %04x:%04x, %s%s%s, path %s\n", (int)id, name.c_str(), guid, SDL_JoystickGetDeviceVendor(deviceIndex),
            SDL_JoystickGetDeviceProduct(deviceIndex), controller ? "a game controller" : "NOT a game controller (no mapping, it can't be bound)",
            SDL_JoystickIsVirtual(deviceIndex) ? ", virtual" : "", Hidden && !SDL_JoystickIsVirtual(deviceIndex) ? ", ignored (hidden run)" : "",
            path ? path : "-");
        fflush(stdout);
    }
    return controller;
}

void Input::LogDriverHints()
{
    const char* hints[] = {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_HIDAPI_SWITCH, SDL_HINT_JOYSTICK_HIDAPI_PS4, SDL_HINT_JOYSTICK_HIDAPI_PS5,
        SDL_HINT_JOYSTICK_HIDAPI_XBOX, SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,
        SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS};
    std::string line = "joystick hints:";
    for (const char* hint : hints)
    {
        const char* value = SDL_GetHint(hint);
        line += std::string(" ") + hint + "=" + (value ? value : "(SDL's default)");
    }
    printf("%s\n", line.c_str());
}

void Input::OpenController(int deviceIndex)
{
    if (!SDL_IsGameController(deviceIndex))
        return;
    bool isVirtual = SDL_JoystickIsVirtual(deviceIndex);
    // a hidden run takes no input from real controllers (it would get a pad someone is playing with), only from its virtual one
    if (Hidden && !isVirtual)
        return;
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(deviceIndex);
    if (FindPad(id))
        return;
    SDL_GameController* controller = SDL_GameControllerOpen(deviceIndex);
    if (!controller)
    {
        fprintf(stderr, "input: can't open controller %d: %s\n", deviceIndex, SDL_GetError());
        return;
    }
    Pad pad;
    pad.Controller = controller;
    pad.Id = id;
    char guid[64];
    SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(deviceIndex), guid, sizeof(guid));
    pad.Guid = guid;
    const char* name = SDL_GameControllerName(controller);
    pad.Name = name ? name : "Controller";
    pad.Type = SDL_GameControllerGetType(controller);
    pad.Virtual = isVirtual;
    pad.HasMotion = SDL_GameControllerHasSensor(controller, SDL_SENSOR_ACCEL);
    OpenPads.push_back(pad);
    EnsureProfile(pad.Guid, pad.Name, pad.Type);
    printf("input: controller %s connected (%s, type %d)\n", pad.Name.c_str(), pad.Guid.c_str(), (int)pad.Type);
    fflush(stdout);
}

void Input::CloseController(SDL_JoystickID id)
{
    for (size_t i = 0; i < OpenPads.size(); i++)
    {
        if (OpenPads[i].Id != id)
            continue;
        printf("input: controller %s disconnected\n", OpenPads[i].Name.c_str());
        SDL_GameControllerClose(OpenPads[i].Controller);
        OpenPads.erase(OpenPads.begin() + i);
        break;
    }
    // what it held is let go
    for (size_t i = 0; i < PadStates.size(); i++)
    {
        if (PadStates[i].first == id)
        {
            PadStates.erase(PadStates.begin() + i);
            break;
        }
    }
    if (LastPad == id)
        LastPad = -1;
    Update();
}

const Input::Pad* Input::FindPad(SDL_JoystickID id) const
{
    for (const Pad& pad : OpenPads)
    {
        if (pad.Id == id)
            return &pad;
    }
    return nullptr;
}

Input::DeviceState& Input::State(SDL_JoystickID source)
{
    if (source == kKeyboard)
        return KeyboardState;
    for (auto& [id, state] : PadStates)
    {
        if (id == source)
            return state;
    }
    PadStates.emplace_back(source, DeviceState());
    return PadStates.back().second;
}

DeviceProfile& Input::ProfileFor(SDL_JoystickID source)
{
    if (source == kKeyboard)
        return *Profile("keyboard");
    if (const Pad* pad = FindPad(source))
        return EnsureProfile(pad->Guid, pad->Name, pad->Type);
    // a --ui-script pad step without a virtual pad (which -1): a pad with the default profile
    return EnsureProfile("script", "Script controller", SDL_CONTROLLER_TYPE_UNKNOWN);
}

void Input::Rumble(int durationMs)
{
    if (!RumbleEnabled)
        return;
    const Pad* pad = FindPad(LastPad);
    if (!pad && !OpenPads.empty())
        pad = &OpenPads.front();
    if (!pad)
        return;
    // the Rumble Pak is one motor that's on or off; both of the pad's at about three quarters
    SDL_GameControllerRumble(pad->Controller, 0xC000, 0xC000, durationMs > 0 ? (Uint32)durationMs : 1000);
}

void Input::StopRumble()
{
    for (const Pad& pad : OpenPads)
        SDL_GameControllerRumble(pad.Controller, 0, 0, 0);
}

std::optional<MotionSample> Input::ReadMotion(bool isWanted)
{
    if (isWanted && ScriptMotion)
        return ScriptMotion;
    Pad* source = nullptr;
    for (Pad& pad : OpenPads)
    {
        if (isWanted && pad.HasMotion && (!source || pad.Id == LastPad))
            source = &pad;
    }
    for (Pad& pad : OpenPads)
    {
        bool isOn = &pad == source;
        if (!pad.HasMotion || pad.IsMotionOn == isOn)
            continue;
        pad.IsMotionOn = isOn;
        // a pad may have no gyroscope, and a refused one reads as still
        (void)SDL_GameControllerSetSensorEnabled(pad.Controller, SDL_SENSOR_ACCEL, isOn ? SDL_TRUE : SDL_FALSE);
        (void)SDL_GameControllerSetSensorEnabled(pad.Controller, SDL_SENSOR_GYRO, isOn ? SDL_TRUE : SDL_FALSE);
    }
    MotionSample sample;
    if (!source || SDL_GameControllerGetSensorData(source->Controller, SDL_SENSOR_ACCEL, sample.Acceleration.data(), 3) != 0)
        return std::nullopt;
    if (SDL_GameControllerGetSensorData(source->Controller, SDL_SENSOR_GYRO, sample.Rotation.data(), 3) != 0)
        sample.Rotation = {};
    // nothing came yet: gravity is always there
    if (sample.Acceleration == std::array<float, 3> {})
        return std::nullopt;
    return sample;
}

MenuAction Input::MenuButton(SDL_JoystickID which, int button) const
{
    MenuAction action = MenuButtonAction(button);
    const Pad* pad = FindPad(which);
    if (!pad)
        return action;
    const DeviceProfile* profile = nullptr;
    for (const DeviceProfile& p : Profiles)
    {
        if (p.Id == pad->Guid)
            profile = &p;
    }
    // MenuButtonAction is Nintendo's (east chooses, south goes back); a positional pad has them the other way round
    if (profile && profile->Layout == FaceLayout::Positional)
    {
        if (button == SDL_CONTROLLER_BUTTON_A)
            return MenuAction::Confirm;
        if (button == SDL_CONTROLLER_BUTTON_B)
            return MenuAction::Back;
        // X clears: west on a positional pad, north on a Nintendo one
        if (button == SDL_CONTROLLER_BUTTON_X)
            return MenuAction::Clear;
        if (button == SDL_CONTROLLER_BUTTON_Y)
            return MenuAction::Extra;
    }
    return action;
}

// ---- the state and the actions

bool Input::PartHeld(const InputPart& part, const DeviceState& state)
{
    return state.Held.count(part) != 0;
}

void Input::SetHeld(DeviceState& state, const InputPart& part, bool held)
{
    if (held)
        state.Held.insert(part);
    else
    {
        state.Held.erase(part);
        state.Suppressed.erase(part);
    }
}

void Input::OnEvent(const SDL_Event& event)
{
    switch (event.type)
    {
    case SDL_KEYDOWN:
    case SDL_KEYUP:
    {
        if (event.key.repeat)
            return;
        SetHeld(KeyboardState, Key(NormalizeKey(event.key.keysym.sym)), event.type == SDL_KEYDOWN);
        break;
    }
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
    {
        LastPad = event.cbutton.which;
        SetHeld(State(event.cbutton.which), Button((SDL_GameControllerButton)event.cbutton.button), event.type == SDL_CONTROLLERBUTTONDOWN);
        break;
    }
    case SDL_CONTROLLERAXISMOTION:
    {
        DeviceState& state = State(event.caxis.which);
        int axis = event.caxis.axis, value = event.caxis.value;
        if (axis == SDL_CONTROLLER_AXIS_RIGHTX)
            state.RightX = value;
        else if (axis == SDL_CONTROLLER_AXIS_RIGHTY)
            state.RightY = value;
        else if (axis == SDL_CONTROLLER_AXIS_LEFTX)
            state.LeftX = value;
        else if (axis == SDL_CONTROLLER_AXIS_LEFTY)
            state.LeftY = value;
        int threshold = IsTrigger(axis) ? kTriggerThreshold : kStickThreshold;
        SetHeld(state, Axis((SDL_GameControllerAxis)axis, 1), value > threshold);
        SetHeld(state, Axis((SDL_GameControllerAxis)axis, -1), value < -threshold);
        if (std::abs(value) > threshold)
            LastPad = event.caxis.which;
        break;
    }
    default:
        return;
    }
    Update();
}

void Input::ReleaseAll()
{
    KeyboardState = DeviceState();
    PadStates.clear();
    Update();
}

void Input::Update()
{
    auto now = Clock::now();
    std::array<bool, kActionCount> next {};
    std::array<SDL_JoystickID, kActionCount> source;
    source.fill(kKeyboard);

    auto device = [&](SDL_JoystickID id, DeviceState& state)
    {
        const DeviceProfile& profile = ProfileFor(id);
        // the combos first, since one that's on keeps its parts from the single bindings below
        for (int a = 0; a < kActionCount; a++)
        {
            for (int alt = 0; alt < 2; alt++)
            {
                const Binding& b = alt ? profile.Map[a].Alt : profile.Map[a].Primary;
                if (b.Parts.size() < 2)
                    continue;
                bool all = std::all_of(b.Parts.begin(), b.Parts.end(), [&](const InputPart& p) { return PartHeld(p, state); });
                bool on = false;
                if (!all)
                    state.Since[a][alt] = {};
                else if (profile.Keyboard)
                    on = true;
                else
                {
                    if (state.Since[a][alt] == Clock::time_point())
                        state.Since[a][alt] = now;
                    on = now - state.Since[a][alt] >= std::chrono::milliseconds(kComboHoldMs);
                }
                if (on && !state.ComboOn[a][alt])
                {
                    for (const InputPart& p : b.Parts)
                        state.Suppressed.insert(p);
                }
                state.ComboOn[a][alt] = on;
                if (on && !next[a])
                {
                    next[a] = true;
                    source[a] = id;
                }
            }
        }
        for (int a = 0; a < kActionCount; a++)
        {
            for (int alt = 0; alt < 2; alt++)
            {
                const Binding& b = alt ? profile.Map[a].Alt : profile.Map[a].Primary;
                if (b.Parts.size() != 1)
                    continue;
                const InputPart& p = b.Parts[0];
                if (PartHeld(p, state) && !state.Suppressed.count(p) && !next[a])
                {
                    next[a] = true;
                    source[a] = id;
                }
            }
        }
    };
    device(kKeyboard, KeyboardState);
    for (auto& [id, state] : PadStates)
        device(id, state);

    // the pause menu can always be reached: Esc on a keyboard, Guide on a pad, when nothing is bound to it there
    {
        const DeviceProfile& keyboard = *Profile("keyboard");
        if (keyboard.Map[(int)Action::Pause].Primary.Empty() && keyboard.Map[(int)Action::Pause].Alt.Empty()
            && PartHeld(Key(SDLK_ESCAPE), KeyboardState))
            next[(int)Action::Pause] = true;
    }

    std::vector<std::pair<Action, bool>> edges;
    std::vector<SDL_JoystickID> sources;
    melonDS::u32 mask = 0;
    for (int a = 0; a < kActionCount; a++)
    {
        if (a < kDsButtonCount && next[a])
            mask |= 1u << a;
        if (next[a] != Active[a])
        {
            if (IsHeldAction((Action)a) || next[a])
            {
                edges.emplace_back((Action)a, next[a]);
                sources.push_back(source[a]);
            }
        }
    }
    Active = next;
    Mask = mask;
    // after the state is stored, since an action may change it (a menu opening releases everything)
    for (size_t i = 0; i < edges.size(); i++)
    {
        if (OnAction)
            OnAction(edges[i].first, edges[i].second, sources[i]);
    }
}

void Input::Tick()
{
    auto now = Clock::now();
    float dt = std::min(std::chrono::duration<float>(now - LastTick).count(), 0.1f);
    LastTick = now;
    if (CaptureOn && now >= CaptureUntil)
        FinishCapture(CaptureResult::TimedOut);
    // combos held long enough
    Update();

    // Touch cursor: the right stick pushed furthest, unless bound or panning the camera.
    float bestX = 0, bestY = 0;
    bool unusedLeft = false;
    CameraSticks(bestX, bestY, unusedLeft, 1.f);
    float best = RightStickMovesCursor ? std::hypot(bestX, bestY) : 0.f;
    if (best > kCursorDeadZone)
    {
        // slow near the middle for aiming, fast at the edge
        float s = std::min((best - kCursorDeadZone) / (1 - kCursorDeadZone), 1.f);
        float speed = kCursorSpeed * s * s;
        CursorX = std::clamp(CursorX + bestX / best * speed * dt, 0.f, 255.f);
        CursorY = std::clamp(CursorY + bestY / best * speed * dt, 0.f, 191.f);
        CursorShownUntil = now + std::chrono::milliseconds(kCursorShowMs);
    }
    if (Active[(int)Action::TouchTap])
        CursorShownUntil = now + std::chrono::milliseconds(kCursorShowMs);
}

bool Input::BindsRightStick(const DeviceProfile& profile)
{
    for (const ActionBinding& pair : profile.Map)
    {
        for (const Binding* b : {&pair.Primary, &pair.Alt})
        {
            for (const InputPart& p : b->Parts)
            {
                if (p.Type == InputPart::Kind::Axis && (p.Code == SDL_CONTROLLER_AXIS_RIGHTX || p.Code == SDL_CONTROLLER_AXIS_RIGHTY))
                    return true;
            }
        }
    }
    return false;
}

void Input::CameraSticks(float& rightX, float& rightY, bool& isLeftStickPushed, float leftThreshold)
{
    rightX = rightY = 0.f;
    isLeftStickPushed = false;
    float best = 0;
    for (auto& [id, state] : PadStates)
    {
        float lx = state.LeftX / 32767.f, ly = state.LeftY / 32767.f;
        isLeftStickPushed = isLeftStickPushed || std::max(std::fabs(lx), std::fabs(ly)) > leftThreshold;
        if (BindsRightStick(ProfileFor(id)))
            continue;
        float x = state.RightX / 32767.f, y = state.RightY / 32767.f;
        float m = std::hypot(x, y);
        if (m > best)
        {
            best = m;
            rightX = x;
            rightY = y;
        }
    }
}

std::array<float, 4> Input::RawSticks() const
{
    constexpr SDL_GameControllerAxis AXES[] = {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_RIGHTX,
        SDL_CONTROLLER_AXIS_RIGHTY};
    std::array<float, 4> best {};
    float furthest = 0.f;
    for (const Pad& pad : OpenPads)
    {
        std::array<float, 4> sticks {};
        float push = 0.f;
        for (size_t i = 0; i < sticks.size(); i++)
        {
            sticks[i] = std::max(SDL_GameControllerGetAxis(pad.Controller, AXES[i]) / 32767.f, -1.f);
            push = std::max(push, std::fabs(sticks[i]));
        }
        if (push > furthest)
        {
            furthest = push;
            best = sticks;
        }
    }
    return best;
}

Input::Cursor Input::GetCursor() const
{
    Cursor cursor;
    cursor.X = CursorX;
    cursor.Y = CursorY;
    cursor.Pressed = Active[(int)Action::TouchTap];
    cursor.Visible = Clock::now() < CursorShownUntil || cursor.Pressed;
    return cursor;
}

namespace
{

std::set<InputPart> HeldKeys(SDL_Keycode key, Uint16 mod)
{
    std::set<InputPart> held {Key(NormalizeKey(key))};
    if (mod & KMOD_CTRL) held.insert(Key(SDLK_LCTRL));
    if (mod & KMOD_ALT) held.insert(Key(SDLK_LALT));
    if (mod & KMOD_LSHIFT) held.insert(Key(SDLK_LSHIFT));
    if (mod & KMOD_RSHIFT) held.insert(Key(SDLK_RSHIFT));
    return held;
}

}

bool Input::TakesKey(SDL_Keycode key, Uint16 mod)
{
    std::set<InputPart> held = HeldKeys(key, mod);
    const InputPart pressed = Key(NormalizeKey(key)), ctrl = Key(SDLK_LCTRL);
    auto takes = [&](const Binding& b)
    {
        auto has = [&](const InputPart& part) { return std::find(b.Parts.begin(), b.Parts.end(), part) != b.Parts.end(); };
        return has(pressed) && has(ctrl) == (held.count(ctrl) != 0)
            && std::all_of(b.Parts.begin(), b.Parts.end(), [&](const InputPart& p) { return held.count(p) != 0; });
    };
    const DeviceProfile& keyboard = *Profile("keyboard");
    return std::any_of(keyboard.Map.begin(), keyboard.Map.end(), [&](const ActionBinding& b) { return takes(b.Primary) || takes(b.Alt); });
}

void Input::TypeKeyHotkeys(SDL_Keycode key, Uint16 mod)
{
    std::set<InputPart> held = HeldKeys(key, mod);
    const DeviceProfile& keyboard = *Profile("keyboard");
    for (int a = kDsButtonCount; a < kActionCount; a++)
    {
        for (const Binding* b : {&keyboard.Map[a].Primary, &keyboard.Map[a].Alt})
        {
            // exactly these keys: F9 doesn't also fire a Ctrl + F9
            if (b->Empty() || b->Parts.size() != held.size()
                || !std::all_of(b->Parts.begin(), b->Parts.end(), [&](const InputPart& p) { return held.count(p) != 0; }))
                continue;
            if (OnAction)
            {
                OnAction((Action)a, true, kKeyboard);
                if (IsHeldAction((Action)a))
                    OnAction((Action)a, false, kKeyboard);
            }
            break;
        }
    }
}

}
