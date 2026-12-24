#include "UiScriptRunner.h"

#include <cstdio>
#include <utility>

#include "EmulatorThread.h"
#include "Input.h"
#include "Library.h"
#include "MetadataSync.h"
#include "ui/Ui.h"

using namespace melonDS;

namespace Frontend
{

UiScriptRunner::UiScriptRunner(std::vector<UiStep> script, MelonDSAndroid::MelonInstance* const& emu, const u32& presentedThisGame, Ui::App& ui,
    Library& library, MetadataSync& metadata, EmulatorThread& emuThread, bool& running, SDL_Window* const& window, Input& input,
    const std::atomic<u32>& currentFrame, bool& paused, std::function<void(const std::string&)> windowShot,
    std::function<void(const std::string&)> screenshot)
    : script(std::move(script)), emu(emu), presentedThisGame(presentedThisGame), ui(ui), library(library), metadata(metadata), emuThread(emuThread),
      running(running), window(window), input(input), currentFrame(currentFrame), paused(paused), windowShot(std::move(windowShot)),
      screenshot(std::move(screenshot))
{
}

void UiScriptRunner::Tick()
{
    if (script.empty() || scriptEnded)
        return;
    // on the library right away, with a game once its first frame is shown
    if (!scriptStarted)
    {
        if (emu && presentedThisGame == 0)
            return;
        scriptStarted = true;
    }
    if (scriptDelay > 0)
    {
        scriptDelay--;
        return;
    }
    if (std::chrono::steady_clock::now() < scriptSleepUntil)
        return;
    // a save or load from the menus finishes first (the menus close when it's done)
    if (ui.Busy)
        return;
    if (scriptRelease)
    {
        std::function<void()> release = std::move(scriptRelease);
        scriptRelease = nullptr;
        release();
        scriptDelay = 1;
        return;
    }
    if (scriptWaitScan)
    {
        if (library.Busy())
            return;
        scriptWaitScan = false;
        printf("script: the library's scan is done (%zu games)\n", library.Entries()->size());
        scriptDelay = 1;
        return;
    }
    if (scriptWaitSync)
    {
        // idle, with its art drawn, for a few passes in a row (a publish lands a frame before the art is asked for)
        bool quiet = !metadata.Busy() && !ui.ArtPending();
        scriptSyncQuiet = quiet ? scriptSyncQuiet + 1 : 0;
        if (scriptSyncQuiet < 4)
            return;
        scriptWaitSync = false;
        printf("script: the metadata sync is idle (requests: %s)\n", metadata.RequestCounts().c_str());
        scriptDelay = 1;
        return;
    }
    if (scriptWaitFrame)
    {
        if (emu && emuThread.HeldAt() != scriptFrame && !emuThread.IsFinished())
            return;
        scriptWaitFrame = false;
        printf("script: held at frame %u\n", scriptFrame);
    }
    if (scriptPos >= script.size())
    {
        scriptEnded = true;
        running = false;
        return;
    }
    const Frontend::UiStep& step = script[scriptPos++];
    printf("script %d: %s\n", step.Line, step.Text.c_str());
    fflush(stdout);
    using Kind = Frontend::UiStep::Kind;
    switch (step.Type)
    {
    case Kind::Action:
    {
        using Frontend::MenuAction;
        const std::string& a = step.Arg;
        MenuAction action = a == "up" ? MenuAction::Up : a == "down" ? MenuAction::Down : a == "left" ? MenuAction::Left
            : a == "right" ? MenuAction::Right : a == "confirm" ? MenuAction::Confirm : a == "back" ? MenuAction::Back
            : a == "tab-next" ? MenuAction::TabNext : a == "tab-prev" ? MenuAction::TabPrev : a == "clear" ? MenuAction::Clear
            : a == "extra" ? MenuAction::Extra : a == "details" ? MenuAction::Details : MenuAction::Menu;
        ui.Inject(action);
        scriptDelay = 1;
        break;
    }
    case Kind::HoldConfirm:
        // longer than HoldPress's half second, by the clock and by a hidden run's 60 passes a second
        ui.InjectConfirm(true);
        scriptRelease = [&ui = ui] { ui.InjectConfirm(false); };
        scriptDelay = 40;
        scriptSleepUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(700);
        break;
    case Kind::Text:
        ui.InjectText(step.Arg);
        scriptDelay = 1;
        break;
    case Kind::Key:
    {
        SDL_Keycode key = SDL_GetKeyFromName(step.Arg.c_str());
        if (key == SDLK_UNKNOWN)
        {
            fprintf(stderr, "script %d: unknown key %s\n", step.Line, step.Arg.c_str());
            break;
        }
        SDL_Event event {};
        event.type = SDL_KEYDOWN;
        event.key.windowID = SDL_GetWindowID(window);
        event.key.state = SDL_PRESSED;
        event.key.keysym.sym = key;
        event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
        SDL_PushEvent(&event);
        event.type = SDL_KEYUP;
        event.key.state = SDL_RELEASED;
        scriptRelease = [event]() mutable { SDL_PushEvent(&event); };
        break;
    }
    case Kind::KeyDown:
    case Kind::KeyUp:
    case Kind::KeyRepeat:
    {
        SDL_Keycode key = SDL_GetKeyFromName(step.Arg.c_str());
        if (key == SDLK_UNKNOWN)
        {
            fprintf(stderr, "script %d: unknown key %s\n", step.Line, step.Arg.c_str());
            break;
        }
        SDL_Event event {};
        bool down = step.Type != Kind::KeyUp;
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.windowID = SDL_GetWindowID(window);
        event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        event.key.keysym.sym = key;
        event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
        // key-repeat: the KEYDOWNs a held key sends after its first one
        event.key.repeat = step.Type == Kind::KeyRepeat ? 1 : 0;
        SDL_PushEvent(&event);
        scriptDelay = 1;
        break;
    }
    case Kind::Pad:
    case Kind::PadDown:
    case Kind::PadUp:
    {
        SDL_GameControllerButton button = SDL_GameControllerGetButtonFromString(step.Arg.c_str());
        if (button == SDL_CONTROLLER_BUTTON_INVALID)
        {
            fprintf(stderr, "script %d: unknown controller button %s\n", step.Line, step.Arg.c_str());
            break;
        }
        bool press = step.Type != Kind::PadUp, release = step.Type != Kind::PadDown;
        // the virtual pad's button, through SDL's events, or else an event as a pad with no id (-1) would send it
        auto set = [&input = input, button](bool down)
        {
            if (input.HasVirtualPad())
            {
                input.SetVirtualButton(button, down);
                return;
            }
            SDL_Event event {};
            event.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
            event.cbutton.which = -1;
            event.cbutton.button = (Uint8)button;
            event.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
            SDL_PushEvent(&event);
        };
        if (press && release)
        {
            set(true);
            scriptRelease = [set] { set(false); };
        }
        else
        {
            set(press);
            scriptDelay = 1;
        }
        break;
    }
    case Kind::MouseDown:
    case Kind::MouseUp:
    {
        // Move the pointer first: ImGui takes a click where the mouse last moved.
        SDL_Event motion {};
        motion.type = SDL_MOUSEMOTION;
        motion.motion.windowID = SDL_GetWindowID(window);
        motion.motion.x = step.Value;
        motion.motion.y = (int)step.Number;
        motion.motion.state = step.Type == Kind::MouseUp ? SDL_BUTTON_LMASK : 0;
        SDL_PushEvent(&motion);
        SDL_Event event {};
        bool down = step.Type == Kind::MouseDown;
        event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        event.button.windowID = SDL_GetWindowID(window);
        event.button.button = SDL_BUTTON_LEFT;
        event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
        event.button.clicks = 1;
        event.button.x = step.Value;
        event.button.y = (int)step.Number;
        SDL_PushEvent(&event);
        scriptMouseHeld = down;
        scriptDelay = 1;
        break;
    }
    case Kind::MouseMove:
    {
        // a drag's move: the button held since the last mouse-down
        SDL_Event motion {};
        motion.type = SDL_MOUSEMOTION;
        motion.motion.windowID = SDL_GetWindowID(window);
        motion.motion.x = step.Value;
        motion.motion.y = (int)step.Number;
        motion.motion.state = scriptMouseHeld ? SDL_BUTTON_LMASK : 0;
        SDL_PushEvent(&motion);
        scriptDelay = 1;
        break;
    }
    case Kind::Wheel:
    {
        SDL_Event wheel {};
        wheel.type = SDL_MOUSEWHEEL;
        wheel.wheel.windowID = SDL_GetWindowID(window);
        wheel.wheel.y = step.Value;
        wheel.wheel.preciseY = (float)step.Value;
        wheel.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
        SDL_PushEvent(&wheel);
        scriptDelay = 1;
        break;
    }
    case Kind::Axis:
    {
        SDL_GameControllerAxis axis = SDL_GameControllerGetAxisFromString(step.Arg.c_str());
        if (axis == SDL_CONTROLLER_AXIS_INVALID || !input.HasVirtualPad())
        {
            fprintf(stderr, "script %d: axis %s needs --virtual-pad and an SDL axis name\n", step.Line, step.Arg.c_str());
            break;
        }
        input.SetVirtualAxis(axis, step.Value);
        scriptDelay = 1;
        break;
    }
    case Kind::Motion:
        input.SetScriptMotion(step.Motion);
        scriptDelay = 1;
        break;
    case Kind::Wait:
        scriptDelay = (int)step.Number;
        break;
    case Kind::Sleep:
        scriptSleepUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(step.Number);
        break;
    case Kind::Frame:
        if (!emu)
            fprintf(stderr, "script %d: frame %u: no game is running\n", step.Line, step.Number);
        else if (ui.IsOpen())
            fprintf(stderr, "script %d: frame %u: a menu is open, close it first\n", step.Line, step.Number);
        else if (emuThread.HeldAt() == step.Number)
            break;
        else if (currentFrame > step.Number)
            fprintf(stderr, "script %d: frame %u: the game is past it (frame %u)\n", step.Line, step.Number, currentFrame.load());
        else
        {
            // held there, from wherever it is now (running, or held at an earlier frame)
            emuThread.HoldAt(step.Number);
            if (emuThread.IsPaused())
            {
                paused = false;
                emuThread.Resume();
            }
            scriptFrame = step.Number;
            scriptWaitFrame = true;
        }
        break;
    case Kind::Shot:
        windowShot(step.Arg);
        break;
    case Kind::Screenshot:
        screenshot(step.Arg);
        break;
    case Kind::WaitScan:
        scriptWaitScan = true;
        break;
    case Kind::WaitSync:
        scriptWaitSync = true;
        scriptSyncQuiet = 0;
        break;
    case Kind::Quit:
        scriptEnded = true;
        running = false;
        break;
    }
}

}
