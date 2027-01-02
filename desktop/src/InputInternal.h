// What the Input*.cpp files share: the action table, the binding builders and the controller kinds; private to those files.
#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "Input.h"
#include "picojson/picojson.h"

using Clock = std::chrono::steady_clock;

namespace Frontend
{

struct ActionInfo { const char* Key; const char* Label; bool Held; };
const ActionInfo kActions[kActionCount] = {
    {"A", "A", true}, {"B", "B", true}, {"SELECT", "Select", true}, {"START", "Start", true},
    {"RIGHT", "Right", true}, {"LEFT", "Left", true}, {"UP", "Up", true}, {"DOWN", "Down", true},
    {"R", "R", true}, {"L", "L", true}, {"X", "X", true}, {"Y", "Y", true},
    {"TOUCH_TAP", "Tap the touch screen", true},
    {"PAUSE", "Pause menu", false},
    {"FAST_FORWARD_HOLD", "Fast forward (hold)", true},
    {"FAST_FORWARD", "Fast forward (on/off)", false},
    {"QUICK_SAVE", "Quick save", false},
    {"QUICK_LOAD", "Quick load", false},
    {"SWAP_SCREENS", "Swap screens", false},
    {"DETACH_SCREENS", "Detach screens", false},
    {"SCREENSHOT", "Screenshot", false},
    {"FULLSCREEN", "Fullscreen", false},
    {"REWIND", "Rewind", false},
    {"CAMERA_ZOOM", "Wide camera zoom", false},
    {"HINGE", "Toggle lid", false},
    {"MICROPHONE", "Toggle microphone", false},
    {"RESET", "Reset", false},
};

InputPart Key(SDL_Keycode key);
InputPart Button(SDL_GameControllerButton button);
InputPart Axis(SDL_GameControllerAxis axis, int dir);
Binding One(InputPart part);
Binding Two(InputPart a, InputPart b);
SDL_Keycode NormalizeKey(SDL_Keycode key);
bool IsNintendo(SDL_GameControllerType type);
bool IsSony(SDL_GameControllerType type);

// device [id]'s in [devices], or null
template <class Devices>
auto FindDevice(Devices& devices, const std::string& id) -> decltype(devices.data())
{
    for (auto& device : devices)
    {
        if (device.Id == id)
            return &device;
    }
    return nullptr;
}

// a known device plugged in: its name and type as SDL says now, where SDL knows them
void UpdateDevice(DeviceProfile& device, const std::string& name, SDL_GameControllerType type);

// the form of the devices in both files; [isDamaged] is set when something in [value] is left out
picojson::value DevicesJson(const std::vector<DeviceProfile>& devices);
std::vector<DeviceProfile> DevicesFromJson(const picojson::value& value, bool& isDamaged);
// [file]'s JSON, none when it's missing or can't be read at all; [isDamaged] is set when it wasn't read whole
std::optional<picojson::value> ReadInputFile(const std::filesystem::path& file, bool& isDamaged);
// [root] to [file], with a copy of a damaged one kept as a .bad file first; false when one of the two fails, with [file] as it was
bool WriteInputFile(const std::filesystem::path& file, const picojson::value& root, bool& isDamaged);

}
