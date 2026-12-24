// Vsync times from the main window's monitor, on the monotonicNanos() clock: on Windows DXGI WaitForVBlank, on Linux the kernel's DRM
// vblank times (libdrm), or the main window's swaps when no DRM output can be used (README-details.md, "The vsync source on Linux").
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <SDL.h>

#include "renderer/FramePacing.h"

namespace Frontend
{

class VsyncSource
{
public:
    ~VsyncSource();

    // Starts the thread on [window]'s monitor (on Linux, with the swaps as the vsyncs while its DRM waits don't work); false if no window
    // handle, an old thread still waits, or the test switch asks for the timer
    bool Start(SDL_Window* window);
    // stops the thread and waits for it, at most half a second: a wait that never returns (a display that's gone) is left to end on its own
    void Stop();
    bool IsRunning() const { return Handle.joinable() || SwapFallback; }
    // UI thread, Linux: the main window went to another display (SDL_WINDOWEVENT_DISPLAY_CHANGED), whose output the thread looks for
    void OnDisplayChanged(SDL_Window* window);
    // UI thread: the main window's swap returned at [ns], a vsync while the swaps are the source
    void OnSwap(int64_t ns);

    // the vsyncs so far, one tracker for the source's life (each thread run writes it in turn), so the emulator thread can keep the pointer
    const DisplayVsyncTracker* Tracker() const { return &Shared->Tracker; }
    // how many vsyncs the threads have seen
    uint64_t Count() const;
    // waits up to [timeoutMs] for a vsync after the [seen]th one, and returns the count then (still [seen] when none came); while the
    // swaps are the source it never waits, since only the caller's own swap would end the wait
    uint64_t WaitAfter(uint64_t seen, int timeoutMs) const;

private:
    // Linux: the main window's display as SDL gives it, which the thread finds the DRM output of
    struct Display
    {
        std::string Name;
        int Width = 0, Height = 0, RefreshHz = 0;
    };
    // what the thread uses, held by it as well, so one left waiting by Stop never touches freed memory
    struct State
    {
        DisplayVsyncTracker Tracker;
        void* Window = nullptr; // the main window's HWND, set before each run
        std::atomic_bool StopRequested = false;
        mutable std::mutex Lock;
        mutable std::condition_variable Signal;
        uint64_t Count = 0;     // under Lock
        bool Exited = true;     // under Lock: no thread runs on it
        Display Shown;          // under Lock, Linux: the main window's display
        uint64_t ShownChanges = 0; // under Lock: one more each time Shown is set
        std::condition_variable LookAgain; // Linux: Shown was set or a stop asked for, for the thread's pause without an output
        bool ThreadFeeds = false;  // under Lock, Linux: the thread's DRM waits work, so the swaps don't feed the tracker
        bool TestBadCrtc = false;  // Linux: the test switch's failing waits (MELONADE_TEST_VSYNC_SOURCE=bad-crtc), set before each run
    };
    static void Run(std::shared_ptr<State> state);
    // a vsync at [vsyncNs] to the tracker and the waiters, from the thread or (not [fromThread]) a swap, which only feeds while the
    // thread doesn't
    static void Publish(State& state, int64_t vsyncNs, bool fromThread);

    std::shared_ptr<State> Shared = std::make_shared<State>();
    std::thread Handle;
    // Linux: started, so the main window's swaps are the vsyncs whenever the thread's DRM waits don't work (OnSwap); UI thread
    bool SwapFallback = false;
};

}
