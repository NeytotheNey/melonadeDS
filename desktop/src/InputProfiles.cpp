#include "Input.h"

#include <algorithm>
#include <cstdio>

#include "InputInternal.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// more devices than anyone has, and more controller types than SDL has
constexpr size_t MAX_DEVICES = 256;
constexpr double MAX_CONTROLLER_TYPE = 255;

// the face buttons trade places between the two layouts: south and east, west and north
int SwapFace(int button)
{
    switch (button)
    {
    case SDL_CONTROLLER_BUTTON_A: return SDL_CONTROLLER_BUTTON_B;
    case SDL_CONTROLLER_BUTTON_B: return SDL_CONTROLLER_BUTTON_A;
    case SDL_CONTROLLER_BUTTON_X: return SDL_CONTROLLER_BUTTON_Y;
    case SDL_CONTROLLER_BUTTON_Y: return SDL_CONTROLLER_BUTTON_X;
    default: return button;
    }
}

picojson::value BindingJson(const Binding& binding)
{
    picojson::array parts;
    for (const InputPart& part : binding.Parts)
        parts.emplace_back(PartName(part));
    return picojson::value(parts);
}

Binding BindingFromJson(const picojson::value& value, bool& isDamaged)
{
    Binding binding;
    if (!value.is<picojson::array>())
    {
        isDamaged = true;
        return binding;
    }
    for (const picojson::value& item : value.get<picojson::array>())
    {
        InputPart part;
        if (item.is<std::string>() && ParsePart(item.get<std::string>(), part) && binding.Parts.size() < 3)
            binding.Parts.push_back(part);
        else
            isDamaged = true;
    }
    return binding;
}

int ActionFromKey(const std::string& key)
{
    for (int i = 0; i < kActionCount; i++)
    {
        if (key == kActions[i].Key)
            return i;
    }
    return -1;
}

DeviceProfile DeviceFromJson(const std::string& id, const picojson::value& value, bool& isDamaged)
{
    DeviceProfile profile;
    profile.Id = id;
    profile.Keyboard = id == "keyboard";
    profile.Name = value.get("name").is<std::string>() ? value.get("name").get<std::string>() : id;
    double type = value.get("type").is<double>() ? value.get("type").get<double>() : 0;
    profile.Type = type > 0 && type <= MAX_CONTROLLER_TYPE ? (SDL_GameControllerType)(int)type : SDL_CONTROLLER_TYPE_UNKNOWN;
    profile.Layout = value.get("layout").is<std::string>() && value.get("layout").get<std::string>() == "nintendo"
        ? FaceLayout::Nintendo : FaceLayout::Positional;
    // the defaults first, so an action the file doesn't name (a newer one) has its default
    if (profile.Keyboard)
        SetKeyboardDefaults(profile);
    else
        SetControllerDefaults(profile);
    const picojson::value& bindings = value.get("bindings");
    if (!bindings.is<picojson::object>())
    {
        // (a device may name no bindings at all)
        isDamaged = isDamaged || !bindings.is<picojson::null>();
        return profile;
    }
    for (const auto& [key, pair] : bindings.get<picojson::object>())
    {
        int action = ActionFromKey(key);
        if (action < 0 || !pair.is<picojson::array>())
        {
            isDamaged = true;
            continue;
        }
        const picojson::array& list = pair.get<picojson::array>();
        profile.Map[action].Primary = list.size() > 0 ? BindingFromJson(list[0], isDamaged) : Binding();
        profile.Map[action].Alt = list.size() > 1 ? BindingFromJson(list[1], isDamaged) : Binding();
        isDamaged = isDamaged || list.size() > 2;
    }
    return profile;
}

}

std::vector<DeviceProfile> DevicesFromJson(const picojson::value& value, bool& isDamaged)
{
    std::vector<DeviceProfile> devices;
    if (!value.is<picojson::object>())
    {
        isDamaged = true;
        return devices;
    }
    for (const auto& [id, device] : value.get<picojson::object>())
    {
        if (!device.is<picojson::object>() || devices.size() >= MAX_DEVICES)
            isDamaged = true;
        else
            devices.push_back(DeviceFromJson(id, device, isDamaged));
    }
    return devices;
}

picojson::value DevicesJson(const std::vector<DeviceProfile>& profiles)
{
    picojson::object devices;
    for (const DeviceProfile& profile : profiles)
    {
        picojson::object device;
        device["name"] = picojson::value(profile.Name);
        if (!profile.Keyboard)
        {
            device["type"] = picojson::value((double)profile.Type);
            device["layout"] = picojson::value(std::string(profile.Layout == FaceLayout::Nintendo ? "nintendo" : "positional"));
        }
        picojson::object bindings;
        for (int i = 0; i < kActionCount; i++)
        {
            picojson::array pair;
            pair.push_back(BindingJson(profile.Map[i].Primary));
            pair.push_back(BindingJson(profile.Map[i].Alt));
            bindings[kActions[i].Key] = picojson::value(pair);
        }
        device["bindings"] = picojson::value(bindings);
        devices[profile.Id] = picojson::value(device);
    }
    return picojson::value(devices);
}

const char* ActionKey(Action action) { return kActions[(int)action].Key; }
const char* ActionLabel(Action action) { return kActions[(int)action].Label; }
bool IsHeldAction(Action action) { return kActions[(int)action].Held; }

FaceLayout DefaultLayout(SDL_GameControllerType type)
{
    return IsNintendo(type) ? FaceLayout::Nintendo : FaceLayout::Positional;
}

void SetKeyboardDefaults(DeviceProfile& p)
{
    p.Map = {};
    auto set = [&](Action a, Binding primary, Binding alt = {}) { p.Map[(int)a] = {primary, alt}; };
    // the test frontend's keys, as before
    set(Action::A, One(Key(SDLK_x)));
    set(Action::B, One(Key(SDLK_z)));
    set(Action::X, One(Key(SDLK_s)));
    set(Action::Y, One(Key(SDLK_a)));
    set(Action::L, One(Key(SDLK_q)));
    set(Action::R, One(Key(SDLK_w)));
    set(Action::Start, One(Key(SDLK_RETURN)));
    set(Action::Select, One(Key(SDLK_RSHIFT)), One(Key(SDLK_BACKSPACE)));
    set(Action::Up, One(Key(SDLK_UP)));
    set(Action::Down, One(Key(SDLK_DOWN)));
    set(Action::Left, One(Key(SDLK_LEFT)));
    set(Action::Right, One(Key(SDLK_RIGHT)));
    set(Action::Pause, One(Key(SDLK_ESCAPE)));
    set(Action::FastForwardHold, One(Key(SDLK_TAB)));
    set(Action::FastForward, One(Key(SDLK_BACKQUOTE)));
    set(Action::QuickSave, Two(Key(SDLK_LCTRL), Key(SDLK_s)));
    set(Action::QuickLoad, Two(Key(SDLK_LCTRL), Key(SDLK_l)));
    // the F-keys the test frontend had
    set(Action::SwapScreens, One(Key(SDLK_F1)));
    set(Action::DetachScreens, One(Key(SDLK_F9)));
    set(Action::Screenshot, One(Key(SDLK_F12)));
    set(Action::Fullscreen, One(Key(SDLK_F11)), Two(Key(SDLK_LALT), Key(SDLK_RETURN)));
}

void SetControllerDefaults(DeviceProfile& p)
{
    p.Map = {};
    auto set = [&](Action a, Binding primary, Binding alt = {}) { p.Map[(int)a] = {primary, alt}; };
    bool nintendo = p.Layout == FaceLayout::Nintendo;
    // Nintendo face layout uses the DS's places; positional follows an Xbox pad's labels.
    set(Action::A, One(Button(nintendo ? SDL_CONTROLLER_BUTTON_B : SDL_CONTROLLER_BUTTON_A)));
    set(Action::B, One(Button(nintendo ? SDL_CONTROLLER_BUTTON_A : SDL_CONTROLLER_BUTTON_B)));
    set(Action::X, One(Button(nintendo ? SDL_CONTROLLER_BUTTON_Y : SDL_CONTROLLER_BUTTON_X)));
    set(Action::Y, One(Button(nintendo ? SDL_CONTROLLER_BUTTON_X : SDL_CONTROLLER_BUTTON_Y)));
    set(Action::L, One(Button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)));
    set(Action::R, One(Button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)));
    set(Action::Start, One(Button(SDL_CONTROLLER_BUTTON_START)));
    set(Action::Select, One(Button(SDL_CONTROLLER_BUTTON_BACK)));
    set(Action::Up, One(Button(SDL_CONTROLLER_BUTTON_DPAD_UP)), One(Axis(SDL_CONTROLLER_AXIS_LEFTY, -1)));
    set(Action::Down, One(Button(SDL_CONTROLLER_BUTTON_DPAD_DOWN)), One(Axis(SDL_CONTROLLER_AXIS_LEFTY, 1)));
    set(Action::Left, One(Button(SDL_CONTROLLER_BUTTON_DPAD_LEFT)), One(Axis(SDL_CONTROLLER_AXIS_LEFTX, -1)));
    set(Action::Right, One(Button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)), One(Axis(SDL_CONTROLLER_AXIS_LEFTX, 1)));
    set(Action::TouchTap, One(Axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 1)), One(Button(SDL_CONTROLLER_BUTTON_RIGHTSTICK)));
    // Guide, and Select + Start held for pads whose Guide button doesn't reach SDL
    set(Action::Pause, One(Button(SDL_CONTROLLER_BUTTON_GUIDE)), Two(Button(SDL_CONTROLLER_BUTTON_BACK), Button(SDL_CONTROLLER_BUTTON_START)));
    set(Action::FastForwardHold, One(Axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 1)));
    set(Action::QuickSave, Two(Button(SDL_CONTROLLER_BUTTON_BACK), Button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)));
    set(Action::QuickLoad, Two(Button(SDL_CONTROLLER_BUTTON_BACK), Button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)));
    set(Action::SwapScreens, One(Button(SDL_CONTROLLER_BUTTON_LEFTSTICK)));
}

// ---- the profiles

void UpdateDevice(DeviceProfile& device, const std::string& name, SDL_GameControllerType type)
{
    if (!name.empty())
        device.Name = name;
    if (type != SDL_CONTROLLER_TYPE_UNKNOWN)
        device.Type = type;
}

DeviceProfile& Input::EnsureProfile(const std::string& id, const std::string& name, SDL_GameControllerType type)
{
    for (DeviceProfile& profile : Profiles)
    {
        if (profile.Id == id)
        {
            UpdateDevice(profile, name, type);
            return profile;
        }
    }
    DeviceProfile profile;
    profile.Id = id;
    profile.Name = name;
    profile.Keyboard = id == "keyboard";
    profile.Type = type;
    if (profile.Keyboard)
        SetKeyboardDefaults(profile);
    else
    {
        profile.Layout = DefaultLayout(type);
        SetControllerDefaults(profile);
    }
    Profiles.push_back(profile);
    printf("input: new profile for %s (%s)\n", name.c_str(), profile.Keyboard ? "keyboard" : profile.Layout == FaceLayout::Nintendo
        ? "Nintendo layout, east = A" : "positional layout, south = A");
    return Profiles.back();
}

void Input::Load(const fs::path& dir, bool hidden)
{
    Hidden = hidden;
    // ReadMotion asks for the sensors' last values, which come up to 1000 times a second
    SDL_EventState(SDL_CONTROLLERSENSORUPDATE, SDL_IGNORE);
    File = dir / "input.json";
    SetsFile = dir / "input_profiles.json";
    Profiles.clear();
    if (std::optional<picojson::value> root = ReadInputFile(File, IsFileDamaged))
    {
        if (root->is<picojson::object>())
            Profiles = DevicesFromJson(root->get("devices"), IsFileDamaged);
        else
            IsFileDamaged = true;
        if (IsFileDamaged)
            fprintf(stderr, "input: parts of %s aren't used, so the next change keeps it as a .bad file\n", PathToUtf8(File).c_str());
    }
    EnsureProfile("keyboard", "Keyboard", SDL_CONTROLLER_TYPE_UNKNOWN);
    LoadSets();
    LastTick = Clock::now();
}

bool Input::Save()
{
    picojson::object root;
    root["version"] = picojson::value(1.0);
    root["devices"] = DevicesJson(Profiles);
    return WriteInputFile(File, picojson::value(root), IsFileDamaged);
}

std::vector<std::string> Input::DeviceIds(const std::string& setId) const
{
    std::vector<std::string> ids {"keyboard"};
    for (const Pad& pad : OpenPads)
    {
        if (std::find(ids.begin(), ids.end(), pad.Guid) == ids.end())
            ids.push_back(pad.Guid);
    }
    const MappingSet* set = FindSet(setId);
    for (const std::vector<DeviceProfile>* devices : {&Profiles, set ? &set->Devices : &Profiles})
    {
        for (const DeviceProfile& profile : *devices)
        {
            if (std::find(ids.begin(), ids.end(), profile.Id) == ids.end())
                ids.push_back(profile.Id);
        }
    }
    return ids;
}

bool Input::IsConnected(const std::string& id) const
{
    if (id == "keyboard")
        return true;
    for (const Pad& pad : OpenPads)
    {
        if (pad.Guid == id)
            return true;
    }
    return false;
}

void Input::SetBinding(const std::string& setId, const std::string& id, Action action, bool alt, const Binding& binding)
{
    DeviceProfile* profile = EditMapping(setId, id);
    if (!profile)
        return;
    (alt ? profile->Map[(int)action].Alt : profile->Map[(int)action].Primary) = binding;
    printf("input: %s: %s %s %s = %s\n", SetName(setId).c_str(), profile->Name.c_str(), ActionKey(action), alt ? "alt" : "primary",
        binding.Empty() ? "(none)" : BindingLabel(binding, *profile).c_str());
    fflush(stdout);
    SaveEdit(setId);
    Update();
}

void Input::ResetDefaults(const std::string& setId, const std::string& id)
{
    DeviceProfile* profile = EditMapping(setId, id);
    if (!profile)
        return;
    if (profile->Keyboard)
        SetKeyboardDefaults(*profile);
    else
    {
        profile->Layout = DefaultLayout(profile->Type);
        SetControllerDefaults(*profile);
    }
    printf("input: %s: %s back to the defaults\n", SetName(setId).c_str(), profile->Name.c_str());
    SaveEdit(setId);
    Update();
}

void Input::SetLayout(const std::string& setId, const std::string& id, FaceLayout layout)
{
    const DeviceProfile* shown = Mapping(setId, id);
    if (!shown || shown->Keyboard || shown->Layout == layout)
        return;
    DeviceProfile* profile = EditMapping(setId, id);
    if (!profile)
        return;
    profile->Layout = layout;
    // the face buttons in every binding trade places, so A stays A by the new layout (and a binding made by hand moves with it)
    for (ActionBinding& pair : profile->Map)
    {
        for (Binding* binding : {&pair.Primary, &pair.Alt})
        {
            for (InputPart& part : binding->Parts)
            {
                if (part.Type == InputPart::Kind::Button)
                    part.Code = SwapFace(part.Code);
            }
        }
    }
    printf("input: %s: %s face layout %s\n", SetName(setId).c_str(), profile->Name.c_str(), layout == FaceLayout::Nintendo ? "nintendo" : "positional");
    SaveEdit(setId);
    Update();
}

void Input::SaveEdit(const std::string& setId)
{
    // a failure is logged, and the change holds until the app closes
    (void)(setId.empty() ? Save() : SaveSets());
}

}
