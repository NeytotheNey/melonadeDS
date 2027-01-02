#include "Input.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "InputInternal.h"

namespace Frontend
{

namespace
{

// for "press a button": a firmer push, so a stick resting off center doesn't bind
constexpr int kCaptureAxisDown = 22000;
constexpr int kCaptureAxisUp = 10000;

}

// ---- press a button to bind

void Input::BeginCapture(const std::string& setId, const std::string& id, Action action, bool alt)
{
    CaptureOn = true;
    CaptureSet = setId;
    CaptureDevice = id;
    CaptureAction = action;
    CaptureAlt = alt;
    CaptureUntil = Clock::now() + std::chrono::milliseconds(kCaptureTimeoutMs);
    CaptureParts.clear();
    CaptureHeld.clear();
    LastCapture = CaptureResult::None;
    printf("input: press something for %s (%s)\n", ActionKey(action), alt ? "alt" : "primary");
    fflush(stdout);
}

std::string Input::CaptureHint() const
{
    return CaptureOn && Clock::now() < HintUntil ? HintText : std::string();
}

void Input::NoteDevice(SDL_JoystickID source)
{
    LastUsed = source;
}

std::string Input::LastDeviceId() const
{
    if (LastUsed == kKeyboard)
        return "keyboard";
    if (const Pad* pad = FindPad(LastUsed))
        return pad->Guid;
    // a --ui-script pad step without a virtual pad (which -1) has a profile of its own
    if (LastUsed == -1)
    {
        for (const DeviceProfile& profile : Profiles)
        {
            if (profile.Id == "script")
                return "script";
        }
    }
    return "keyboard";
}

std::string Input::DeviceName(const std::string& id) const
{
    const DeviceProfile* profile = Mapping(CaptureSet, id);
    return !profile ? id : profile->Keyboard ? "the keyboard" : profile->Name;
}

void Input::CancelCapture()
{
    if (CaptureOn)
        FinishCapture(CaptureResult::Cancelled);
}

void Input::FinishCapture(CaptureResult result)
{
    CaptureOn = false;
    LastCapture = result;
    if (result == CaptureResult::Bound)
        SetBinding(CaptureSet, CaptureDevice, CaptureAction, CaptureAlt, Binding {CaptureParts});
    else
        printf("input: capture %s\n", result == CaptureResult::TimedOut ? "timed out" : "cancelled");
    fflush(stdout);
}

Input::CaptureResult Input::TakeCaptureResult()
{
    CaptureResult result = LastCapture;
    LastCapture = CaptureResult::None;
    return result;
}

float Input::CaptureSecondsLeft() const
{
    return CaptureOn ? std::max(0.f, std::chrono::duration<float>(CaptureUntil - Clock::now()).count()) : 0.f;
}

std::string Input::CaptureText() const
{
    const DeviceProfile* profile = Mapping(CaptureSet, CaptureDevice);
    return profile ? BindingLabel(Binding {CaptureParts}, *profile) : "";
}

bool Input::CaptureEvent(const SDL_Event& event)
{
    if (!CaptureOn)
        return false;
    std::string device;
    InputPart part;
    bool down = false, up = false;
    switch (event.type)
    {
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        if (event.key.repeat)
            return true;
        device = "keyboard";
        part = Key(NormalizeKey(event.key.keysym.sym));
        down = event.type == SDL_KEYDOWN;
        up = !down;
        break;
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
    {
        const Pad* pad = FindPad(event.cbutton.which);
        device = pad ? pad->Guid : "script";
        part = Button((SDL_GameControllerButton)event.cbutton.button);
        down = event.type == SDL_CONTROLLERBUTTONDOWN;
        up = !down;
        break;
    }
    case SDL_CONTROLLERAXISMOTION:
    {
        const Pad* pad = FindPad(event.caxis.which);
        device = pad ? pad->Guid : "script";
        int value = event.caxis.value;
        InputPart pos = Axis((SDL_GameControllerAxis)event.caxis.axis, 1), neg = Axis((SDL_GameControllerAxis)event.caxis.axis, -1);
        if (value > kCaptureAxisDown) { part = pos; down = true; }
        else if (value < -kCaptureAxisDown) { part = neg; down = true; }
        else if (std::abs(value) < kCaptureAxisUp)
        {
            // back in the middle: whichever way it was pushed is let go
            part = CaptureHeld.count(pos) ? pos : neg;
            up = true;
        }
        if (!down && !up)
            return true;
        break;
    }
    default:
        return false;
    }

    // let go, but not pressed for the capture: the menus' own, such as the A that started it, which they'd see as held otherwise
    if (up && (device != CaptureDevice || !CaptureHeld.count(part)))
        return false;
    if (device != CaptureDevice)
    {
        // the other device can cancel: Esc on the keyboard, B (back) on a pad
        bool cancel = (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)
            || (event.type == SDL_CONTROLLERBUTTONDOWN && MenuButton(event.cbutton.which, event.cbutton.button) == MenuAction::Back);
        if (cancel)
        {
            FinishCapture(CaptureResult::Cancelled);
            return true;
        }
        // its tab keys move the capture to it (the setup screen's page follows): L / R on a pad, Q / W or Page Up / Down on the keyboard
        bool tab = event.type == SDL_KEYDOWN ? MenuKeyAction(event.key.keysym.sym) == MenuAction::TabPrev
                || MenuKeyAction(event.key.keysym.sym) == MenuAction::TabNext
            : event.type == SDL_CONTROLLERBUTTONDOWN && (event.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER
                || event.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        if (tab && Mapping(CaptureSet, device))
        {
            printf("input: the capture moves to %s\n", DeviceName(device).c_str());
            fflush(stdout);
            CaptureDevice = device;
            CaptureParts.clear();
            CaptureHeld.clear();
            CaptureUntil = Clock::now() + std::chrono::milliseconds(kCaptureTimeoutMs);
            HintUntil = {};
            return true;
        }
        // anything else is said, rather than dropped without a word
        std::string tabs = "Q/W";
        if (const DeviceProfile* other = Mapping(CaptureSet, device); other && !other->Keyboard)
            tabs = PartLabel(Button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER), *other) + "/" + PartLabel(Button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER), *other);
        HintText = "Waiting for " + DeviceName(CaptureDevice) + ". " + tabs + " switches to " + DeviceName(device) + ".";
        HintUntil = Clock::now() + std::chrono::seconds(4);
        printf("input: %s pressed during the capture: %s\n", DeviceName(device).c_str(), HintText.c_str());
        fflush(stdout);
        return true;
    }
    if (down)
    {
        if (!CaptureHeld.count(part))
        {
            CaptureHeld.insert(part);
            if (CaptureParts.size() < 3 && std::find(CaptureParts.begin(), CaptureParts.end(), part) == CaptureParts.end())
                CaptureParts.push_back(part);
        }
    }
    else
    {
        // The first release ends capture; releases of earlier-held inputs are ignored.
        FinishCapture(CaptureResult::Bound);
    }
    return true;
}

}
