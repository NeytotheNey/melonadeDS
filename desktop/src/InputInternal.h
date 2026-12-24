// What the Input*.cpp files share: the action table, the binding builders and the controller kinds; private to those files.
#pragma once

#include <chrono>

#include "Input.h"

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

}
