// Port of EffectBuildThread.kt: the thread that builds the Lua effects' programs, in a GL context that shares with the UI thread's.
#pragma once

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

#include "render/EffectPrograms.h"

struct SDL_Window;

namespace Frontend
{

// Builds the programs of [set] for all contexts of the current one's share group; null, and none left, if one fails.
std::unique_ptr<ProgramList> BuildPrograms(ProgramSet set);

class EffectBuildThread
{
public:
    // [context], on [window], is for this thread only from now on; with none, every build is refused
    EffectBuildThread(SDL_Window* window, void* context);
    ~EffectBuildThread() { Stop(); }
    EffectBuildThread(const EffectBuildThread&) = delete;
    EffectBuildThread& operator=(const EffectBuildThread&) = delete;

    // Runs [build] after the ones handed over before it, or refuses it without a GL context; UI thread.
    void Start(std::shared_ptr<BackgroundTask> build);
    // Ends the thread, before its context is deleted: it waits for the build that runs, and the later ones don't start.
    void Stop();

private:
    void Run();

    SDL_Window* const Window;
    void* const Context;
    std::mutex Lock;
    std::condition_variable Wake;
    // guarded by the lock
    std::deque<std::shared_ptr<BackgroundTask>> Builds;
    bool StopRequested = false;
    // after what it uses
    std::thread Worker;
};

}
