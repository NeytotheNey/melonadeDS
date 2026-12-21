#include "Input.h"

#include <string>

#include "InputInternal.h"

namespace Frontend
{

namespace
{

std::string ButtonLabel(int button, SDL_GameControllerType type)
{
    bool nintendo = IsNintendo(type), sony = IsSony(type);
    switch (button)
    {
    case SDL_CONTROLLER_BUTTON_A: return nintendo ? "B" : sony ? "Cross" : "A";
    case SDL_CONTROLLER_BUTTON_B: return nintendo ? "A" : sony ? "Circle" : "B";
    case SDL_CONTROLLER_BUTTON_X: return nintendo ? "Y" : sony ? "Square" : "X";
    case SDL_CONTROLLER_BUTTON_Y: return nintendo ? "X" : sony ? "Triangle" : "Y";
    case SDL_CONTROLLER_BUTTON_BACK: return nintendo ? "Minus" : sony ? (type == SDL_CONTROLLER_TYPE_PS5 ? "Create" : "Share") : "View";
    case SDL_CONTROLLER_BUTTON_GUIDE: return nintendo ? "Home" : sony ? "PS" : "Guide";
    case SDL_CONTROLLER_BUTTON_START: return nintendo ? "Plus" : sony ? "Options" : "Menu";
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return sony ? "L3" : "Left stick press";
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return sony ? "R3" : "Right stick press";
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return nintendo ? "L" : sony ? "L1" : "LB";
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return nintendo ? "R" : sony ? "R1" : "RB";
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return "D-pad up";
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "D-pad down";
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "D-pad left";
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return "D-pad right";
    case SDL_CONTROLLER_BUTTON_MISC1: return nintendo ? "Capture" : sony ? "Mic" : "Share";
    case SDL_CONTROLLER_BUTTON_PADDLE1: return "Paddle 1";
    case SDL_CONTROLLER_BUTTON_PADDLE2: return "Paddle 2";
    case SDL_CONTROLLER_BUTTON_PADDLE3: return "Paddle 3";
    case SDL_CONTROLLER_BUTTON_PADDLE4: return "Paddle 4";
    case SDL_CONTROLLER_BUTTON_TOUCHPAD: return "Touchpad";
    default: return "Button " + std::to_string(button);
    }
}

std::string AxisLabel(int axis, int dir, SDL_GameControllerType type)
{
    bool nintendo = IsNintendo(type), sony = IsSony(type);
    switch (axis)
    {
    case SDL_CONTROLLER_AXIS_LEFTX: return dir > 0 ? "Left stick right" : "Left stick left";
    case SDL_CONTROLLER_AXIS_LEFTY: return dir > 0 ? "Left stick down" : "Left stick up";
    case SDL_CONTROLLER_AXIS_RIGHTX: return dir > 0 ? "Right stick right" : "Right stick left";
    case SDL_CONTROLLER_AXIS_RIGHTY: return dir > 0 ? "Right stick down" : "Right stick up";
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return nintendo ? "ZL" : sony ? "L2" : "LT";
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return nintendo ? "ZR" : sony ? "R2" : "RT";
    default: return "Axis " + std::to_string(axis);
    }
}

}

std::string PartName(const InputPart& part)
{
    switch (part.Type)
    {
    case InputPart::Kind::Key: return std::string("key:") + SDL_GetKeyName((SDL_Keycode)part.Code);
    case InputPart::Kind::Button:
    {
        const char* name = SDL_GameControllerGetStringForButton((SDL_GameControllerButton)part.Code);
        return std::string("button:") + (name ? name : "?");
    }
    case InputPart::Kind::Axis:
    {
        const char* name = SDL_GameControllerGetStringForAxis((SDL_GameControllerAxis)part.Code);
        return std::string("axis:") + (part.Dir < 0 ? "-" : "+") + (name ? name : "?");
    }
    default: return "";
    }
}

bool ParsePart(const std::string& text, InputPart& part)
{
    if (text.rfind("key:", 0) == 0)
    {
        SDL_Keycode key = SDL_GetKeyFromName(text.c_str() + 4);
        if (key == SDLK_UNKNOWN)
            return false;
        part = Key(NormalizeKey(key));
        return true;
    }
    if (text.rfind("button:", 0) == 0)
    {
        SDL_GameControllerButton button = SDL_GameControllerGetButtonFromString(text.c_str() + 7);
        if (button == SDL_CONTROLLER_BUTTON_INVALID)
            return false;
        part = Button(button);
        return true;
    }
    if (text.rfind("axis:", 0) == 0 && text.size() > 6 && (text[5] == '+' || text[5] == '-'))
    {
        SDL_GameControllerAxis axis = SDL_GameControllerGetAxisFromString(text.c_str() + 6);
        if (axis == SDL_CONTROLLER_AXIS_INVALID)
            return false;
        part = Axis(axis, text[5] == '-' ? -1 : 1);
        return true;
    }
    return false;
}

std::string PartLabel(const InputPart& part, const DeviceProfile& profile)
{
    switch (part.Type)
    {
    case InputPart::Kind::Key:
        switch (part.Code)
        {
        case SDLK_LCTRL: return "Ctrl";
        case SDLK_LALT: return "Alt";
        case SDLK_LGUI: return "Windows";
        case SDLK_RETURN: return "Enter";
        case SDLK_ESCAPE: return "Esc";
        case SDLK_BACKQUOTE: return "` (backquote)";
        default: return SDL_GetKeyName((SDL_Keycode)part.Code);
        }
    case InputPart::Kind::Button: return ButtonLabel(part.Code, profile.Type);
    case InputPart::Kind::Axis: return AxisLabel(part.Code, part.Dir, profile.Type);
    default: return "";
    }
}

std::string BindingLabel(const Binding& binding, const DeviceProfile& profile)
{
    std::string text;
    for (const InputPart& part : binding.Parts)
    {
        if (!text.empty())
            text += " + ";
        text += PartLabel(part, profile);
    }
    if (binding.Parts.size() > 1 && !profile.Keyboard)
        text += " (hold)";
    return text;
}

}
