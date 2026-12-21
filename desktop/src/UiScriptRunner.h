// --ui-script's runner: it drives the menus and the game from the script, one step after each UI frame drawn.
#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <vector>

#include <SDL.h>

#include "types.h"

#include "UiScript.h"

namespace MelonDSAndroid { class MelonInstance; }
namespace Ui { class App; }

namespace Frontend
{

class EmulatorThread;
class Input;
class Library;
class MetadataSync;

class UiScriptRunner
{
public:
    // main()'s objects the steps read and drive, which all outlive the runner; UI thread only
    UiScriptRunner(std::vector<UiStep> script, MelonDSAndroid::MelonInstance* const& emu, const melonDS::u32& presentedThisGame, Ui::App& ui,
        Library& library, MetadataSync& metadata, EmulatorThread& emuThread, bool& running, SDL_Window* const& window, Input& input,
        const std::atomic<melonDS::u32>& currentFrame, bool& paused, std::function<void(const std::string&)> windowShot,
        std::function<void(const std::string&)> screenshot);

    // one step of --ui-script, after each UI frame drawn
    void Tick();
    bool Ended() const { return scriptEnded; }
    // the steps count UI frames, so the menus draw each pass while a script runs, except during a sleep step
    bool WantsFrames() const
    {
        return !script.empty() && !scriptEnded && std::chrono::steady_clock::now() >= scriptSleepUntil;
    }

private:
    std::vector<UiStep> script;
    size_t scriptPos = 0;
    bool scriptStarted = false, scriptEnded = false;
    int scriptDelay = 0;
    // a sleep step's end (real time)
    std::chrono::steady_clock::time_point scriptSleepUntil {};
    bool scriptWaitFrame = false;
    bool scriptWaitScan = false;
    bool scriptWaitSync = false;
    int scriptSyncQuiet = 0;
    melonDS::u32 scriptFrame = 0;
    std::function<void()> scriptRelease;
    // the left button held by a mouse-down step, for the mouse-move steps of a drag
    bool scriptMouseHeld = false;

    MelonDSAndroid::MelonInstance* const& emu;
    const melonDS::u32& presentedThisGame;
    Ui::App& ui;
    Library& library;
    MetadataSync& metadata;
    EmulatorThread& emuThread;
    bool& running;
    SDL_Window* const& window;
    Input& input;
    const std::atomic<melonDS::u32>& currentFrame;
    bool& paused;
    std::function<void(const std::string&)> windowShot;
    std::function<void(const std::string&)> screenshot;
};

}
