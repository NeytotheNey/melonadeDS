// Input mapping: per-device key and button bindings, stored in input.json.
#pragma once

#include <SDL.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Controls.h"
#include "MotionSample.h"
#include "types.h"

namespace Frontend
{

// What a binding does, with the DS buttons first in MelonInstance::pressKey's bit order
enum class Action
{
    A, B, Select, Start, Right, Left, Up, Down, R, L, X, Y,
    // a tap on the bottom screen at the touch cursor
    TouchTap,
    // hotkeys
    Pause, FastForwardHold, FastForward, QuickSave, QuickLoad, SwapScreens, DetachScreens, Screenshot, Fullscreen, Rewind,
    // the WideMelon camera's next zoom step (the app's CAMERA_ZOOM)
    WideCameraZoom,
    // the app's HINGE, MICROPHONE and RESET
    ToggleLid, ToggleMicrophone, Reset,
    Count
};
constexpr int kActionCount = (int)Action::Count;
constexpr int kDsButtonCount = 12;

// Action names as in input.json: the app's Input names plus the desktop's own.
const char* ActionKey(Action action);
// "Fast forward (hold)"
const char* ActionLabel(Action action);
// held for as long as the binding is (DS buttons, the touch tap, fast forward hold); the others fire once per press
bool IsHeldAction(Action action);

struct InputPart
{
    enum class Kind : uint8_t { None, Key, Button, Axis };
    Kind Type = Kind::None;
    int Code = 0; // SDL_Keycode, SDL_GameControllerButton or SDL_GameControllerAxis
    int Dir = 0;  // an axis: +1 or -1
    bool operator==(const InputPart& other) const { return Type == other.Type && Code == other.Code && Dir == other.Dir; }
    bool operator<(const InputPart& other) const
    {
        return Type != other.Type ? Type < other.Type : Code != other.Code ? Code < other.Code : Dir < other.Dir;
    }
};

// one input, or up to three held together
struct Binding
{
    std::vector<InputPart> Parts;
    bool Empty() const { return Parts.empty(); }
    bool operator==(const Binding& other) const { return Parts == other.Parts; }
};

struct ActionBinding
{
    Binding Primary, Alt;
};

enum class FaceLayout { Nintendo, Positional };

struct DeviceProfile
{
    std::string Id;   // "keyboard", or the controller's GUID
    std::string Name;
    bool Keyboard = false;
    SDL_GameControllerType Type = SDL_CONTROLLER_TYPE_UNKNOWN;
    FaceLayout Layout = FaceLayout::Positional;
    std::array<ActionBinding, kActionCount> Map;
};

// The player's own mapping of several devices, which the menus call a profile; input.json's devices are Default, which has none of these.
struct MappingSet
{
    std::string Id, Name;
    std::vector<DeviceProfile> Devices;
};

FaceLayout DefaultLayout(SDL_GameControllerType type);
// the bindings a new profile gets
void SetKeyboardDefaults(DeviceProfile& profile);
void SetControllerDefaults(DeviceProfile& profile);

// input.json's form: "key:Right Shift", "button:a", "axis:+righttrigger"
std::string PartName(const InputPart& part);
bool ParsePart(const std::string& text, InputPart& part);
// as the device labels it: "Right Shift", "A", "ZR", "Left stick up"; a combo joined with " + ", a controller one with "(hold)"
std::string PartLabel(const InputPart& part, const DeviceProfile& profile);
std::string BindingLabel(const Binding& binding, const DeviceProfile& profile);

class Input
{
public:
    static constexpr int kComboHoldMs = 500;
    static constexpr int kCaptureTimeoutMs = 5000;
    // a source that isn't a controller (keyboard actions, --at key=)
    static constexpr SDL_JoystickID kKeyboard = -2;

    // letters in a profile's name, and how many profiles there can be
    static constexpr size_t MAX_SET_NAME = 40, MAX_SETS = 100;

    // reads [dir]\input.json and input_profiles.json (missing: the defaults); [hidden]: a scripted run, which opens only virtual controllers (--virtual-pad)
    void Load(const std::filesystem::path& dir, bool hidden);
    bool Save();

    // --virtual-pad TYPE creates an SDL virtual controller of that model for tests.
    bool AttachVirtualPad(const std::string& type);
    bool HasVirtualPad() const { return VirtualIndex >= 0; }
    bool SetVirtualButton(int button, bool down);
    bool SetVirtualAxis(int axis, int value);

    // SDL_CONTROLLERDEVICEADDED / REMOVED (and the ones there at the start)
    void OpenController(int deviceIndex);
    // Logs each joystick SDL sees once; false if it is not a game controller and cannot be bound.
    bool DescribeJoystick(int deviceIndex, std::string& name);
    // the SDL hints that decide which drivers see a pad (HIDAPI for Switch, PlayStation and Xbox pads, RawInput, background events)
    static void LogDriverHints();
    void CloseController(SDL_JoystickID id);
    struct Pad
    {
        SDL_GameController* Controller = nullptr;
        SDL_JoystickID Id = -1;
        std::string Guid, Name;
        SDL_GameControllerType Type = SDL_CONTROLLER_TYPE_UNKNOWN;
        bool Virtual = false;
        bool HasMotion = false, IsMotionOn = false;
    };
    const std::vector<Pad>& Pads() const { return OpenPads; }

    // Handles an event the menus did not take; actions go to OnAction, DS buttons to GameMask().
    void OnEvent(const SDL_Event& event);
    // nothing held any more (a menu opened over the game, which takes the input from here on)
    void ReleaseAll();
    // once per pass of the frame loop: combos held long enough fire, the touch cursor moves
    void Tick();
    // the hotkeys a key typed alone fires (--at key=), pressed and released
    void TypeKeyHotkeys(SDL_Keycode key, Uint16 mod);
    // whether a binding takes [key] as pressed with [mod] from its fixed job (KeyTaken.h)
    bool TakesKey(SDL_Keycode key, Uint16 mod);

    // an action started (down) or ended; a once-per-press one only comes down. [source] is the controller it came from, or kKeyboard
    std::function<void(Action action, bool down, SDL_JoystickID source)> OnAction;
    // the DS buttons held, MelonInstance::pressKey's bits
    melonDS::u32 GameMask() const { return Mask; }
    bool TouchTapHeld() const { return Active[(int)Action::TouchTap]; }

    // The right stick's touch cursor in DS bottom-screen pixels; visible while it moves or taps.
    struct Cursor { bool Visible = false; float X = 128, Y = 96; bool Pressed = false; };
    Cursor GetCursor() const;
    // whether the right stick moves the touch cursor (off while it pans the WideMelon camera)
    bool RightStickMovesCursor = true;
    // Right stick of the pad pushed furthest, and whether any left stick passes [leftThreshold].
    void CameraSticks(float& rightX, float& rightY, bool& isLeftStickPushed, float leftThreshold);
    // Left x, y and right x, y of the pad pushed furthest, as Android's raw axes: -1 to 1, right and down positive, no dead zone.
    std::array<float, 4> RawSticks() const;

    // the menus: what a controller's button does there (A and B by the pad's face layout; a pad that isn't open gets Nintendo's)
    MenuAction MenuButton(SDL_JoystickID which, int button) const;

    // the player's sets, without Default, whose id is empty here and below
    const std::vector<MappingSet>& Sets() const { return MappingSets; }
    const MappingSet* FindSet(const std::string& id) const;
    // "Default" for an id that isn't there
    std::string SetName(const std::string& id) const;
    // Each changes the sets and is false when the file can't be written, which holds until the app closes; [id] is the copy's of [from], empty past MAX_SETS.
    bool AddSet(const std::string& name, const std::string& from, std::string& id);
    bool RenameSet(const std::string& id, const std::string& name);
    bool RemoveSet(const std::string& id);
    // the set the game plays with from here on (Default for an id that isn't there), with nothing held; false when it did already
    bool PlaySet(const std::string& id);

    // the devices of [setId] for the setup screen: the keyboard first, then the controllers plugged in, then the others the files know
    std::vector<std::string> DeviceIds(const std::string& setId) const;
    // device [id]'s mapping in [setId], Default's when the set lacks it; valid until the next change
    const DeviceProfile* Mapping(const std::string& setId, const std::string& id) const;
    bool IsConnected(const std::string& id) const;
    // the first change of a device that [setId] lacks copies Default's mapping into it
    void SetBinding(const std::string& setId, const std::string& id, Action action, bool alt, const Binding& binding);
    void ResetDefaults(const std::string& setId, const std::string& id);
    void SetLayout(const std::string& setId, const std::string& id, FaceLayout layout);

    // Binds the next input of device [id] to [action] in [setId]; ends at kCaptureTimeoutMs or on Esc or B.
    void BeginCapture(const std::string& setId, const std::string& id, Action action, bool alt);
    bool Capturing() const { return CaptureOn; }
    void CancelCapture();
    // what's held so far, and the seconds left
    std::string CaptureText() const;
    float CaptureSecondsLeft() const;
    // true when it took the event (every key, button and axis while capturing)
    bool CaptureEvent(const SDL_Event& event);
    enum class CaptureResult { None, Bound, Cancelled, TimedOut };
    // the last capture's end, once
    CaptureResult TakeCaptureResult();
    // the device the capture waits for (it moves to another one when that one's L or R, or Q / W, is pressed during it)
    const std::string& CaptureDeviceId() const { return CaptureDevice; }
    // a press on another device during the capture, said for a few seconds: which device it waits for, and how to switch to the other
    std::string CaptureHint() const;

    // The device that last had input: "keyboard" or a pad's profile id (GUID).
    void NoteDevice(SDL_JoystickID source);
    std::string LastDeviceId() const;
    // a device's name for the menus ("Keyboard", the pad's)
    std::string DeviceName(const std::string& id) const;

    // the controller the game was last played with: rumble goes to it
    void Rumble(int durationMs);
    void StopRumble();
    // The motion of the pad the game was last played with, else of the first one with sensors, on SDL's axes; only that one's sensors are on.
    std::optional<MotionSample> ReadMotion(bool isWanted);
    // --ui-script's motion step: a controller held like this, over the real ones
    void SetScriptMotion(const MotionSample& motion) { ScriptMotion = motion; }
    bool RumbleEnabled = true;

private:
    struct DeviceState
    {
        std::set<InputPart> Held;
        std::set<InputPart> Suppressed;
        // when each combo binding had all its parts held (0: not all held), [action][alt]
        std::array<std::array<std::chrono::steady_clock::time_point, 2>, kActionCount> Since {};
        std::array<std::array<bool, 2>, kActionCount> ComboOn {};
        int RightX = 0, RightY = 0;
        int LeftX = 0, LeftY = 0;
    };
    // whether [profile] binds the right stick, which then neither moves the cursor nor pans the camera
    static bool BindsRightStick(const DeviceProfile& profile);
    DeviceState& State(SDL_JoystickID source);
    // the mapping [source] plays with
    const DeviceProfile& ProfileFor(SDL_JoystickID source);
    // the mapping a change goes to; null when neither the set nor Default has one
    DeviceProfile* EditMapping(const std::string& setId, const std::string& id);
    void SaveEdit(const std::string& setId);
    void LoadSets();
    bool SaveSets();
    const Pad* FindPad(SDL_JoystickID id) const;
    static bool PartHeld(const InputPart& part, const DeviceState& state);
    void Update();
    void SetHeld(DeviceState& state, const InputPart& part, bool held);
    void FinishCapture(CaptureResult result);
    DeviceProfile& EnsureProfile(const std::string& id, const std::string& name, SDL_GameControllerType type);

    std::filesystem::path File, SetsFile;
    // the file is there but wasn't read whole, so a save keeps it as a .bad file first
    bool IsFileDamaged = false, AreSetsDamaged = false;
    bool Hidden = false;
    // Default's, which every device gets when it's first seen
    std::vector<DeviceProfile> Profiles;
    std::vector<MappingSet> MappingSets;
    std::string PlayedSet;
    std::vector<Pad> OpenPads;
    std::set<SDL_JoystickID> Described;
    // the keyboard's state, then each controller's by instance id
    DeviceState KeyboardState;
    std::vector<std::pair<SDL_JoystickID, DeviceState>> PadStates;
    std::array<bool, kActionCount> Active {};
    melonDS::u32 Mask = 0;
    SDL_JoystickID LastPad = -1;
    std::optional<MotionSample> ScriptMotion;
    int VirtualIndex = -1;
    SDL_Joystick* VirtualJoystick = nullptr;

    // the touch cursor
    float CursorX = 128, CursorY = 96;
    std::chrono::steady_clock::time_point CursorShownUntil {};
    std::chrono::steady_clock::time_point LastTick {};

    bool CaptureOn = false;
    std::string CaptureSet, CaptureDevice;
    Action CaptureAction = Action::A;
    bool CaptureAlt = false;
    std::chrono::steady_clock::time_point CaptureUntil {};
    std::vector<InputPart> CaptureParts;
    std::set<InputPart> CaptureHeld;
    CaptureResult LastCapture = CaptureResult::None;
    std::string HintText;
    std::chrono::steady_clock::time_point HintUntil {};
    SDL_JoystickID LastUsed = kKeyboard;
};

}
