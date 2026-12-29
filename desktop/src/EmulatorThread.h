// Desktop emulator thread, a port of emulate() in the app's EmulatorThread.cpp; it owns the running core.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#include <SDL.h>

#include "perf/FrameSampleRing.h"
#include "renderer/FramePacing.h"
#include "types.h"

namespace MelonDSAndroid { class EmulatorCore; class LanSession; class MelonInstance; }

namespace Frontend
{

class EmulatorThread
{
public:
    using Instance = MelonDSAndroid::EmulatorCore;

    // All called on the emulator thread, with its GL context current
    struct Callbacks
    {
        // after EmulatorCore::start(), before the first frame; false stops the thread there
        std::function<bool(Instance&)> OnStart;
        // before the frame numbered [frame] (0 is the first one after the start); false stops before it
        std::function<bool(Instance&, melonDS::u32 frame)> BeforeFrame;
        // after it, with its scanlines and its work time (EmulatorCore::runFrame, plus a glFinish with GpuSync)
        std::function<void(Instance&, melonDS::u32 frame, melonDS::u32 lines, double workMs)> AfterFrame;
        // as the thread ends, before the instance's stop() and destruction
        std::function<void(Instance&)> OnStop;
        // While parked, calls rc_client_idle every IDLE_INTERVAL_MS.
        std::function<void(Instance&)> OnIdle;
        // once, when a command or RequestFinish() has waited a while for the game to finish its save
        std::function<void()> OnLongSave;
    };
    static constexpr int IDLE_INTERVAL_MS = 200;

    ~EmulatorThread();

    // Starts the thread on [window] with [context]; [ds] is [instance] in a DS game, else null; after Stop() it can start again with another.
    void Start(SDL_Window* window, SDL_GLContext context, std::unique_ptr<Instance> instance, MelonDSAndroid::MelonInstance* ds, Callbacks callbacks);
    bool IsRunning() const { return Handle.joinable(); }

    // With [finishSave] a game in the middle of a save runs on until it's finished, 8 s at most, before the thread parks.
    void Pause(bool finishSave = true);
    void Resume();
    bool IsPaused() const { return Paused.load(); }
    // Off runs as fast as it can, for benchmarks (--unthrottled), the same as holding fast forward
    void SetLimitFps(bool enabled) { LimitFps = enabled; }
    void SetFastForward(bool enabled) { FastForward = enabled; }
    // fast forward's pace, times 60 fps (fast_forward_speed_multiplier); 0 or less: as fast as it can
    void SetFastForwardSpeed(float speed) { FastForwardSpeed = speed; }
    bool IsFastForward() const { return FastForward.load(); }
    // glFinish after each frame, so the work time includes the GPU's (--gpu-sync)
    void SetGpuSync(bool enabled) { GpuSync = enabled; }

    // Frame pacing: frames start on [tracker]'s vsync grid when a lock is possible; any thread.
    void SetFramePacing(const DisplayVsyncTracker* tracker, bool vsync, bool buffer)
    {
        Tracker = tracker;
        PacingVsync = vsync;
        PacingBuffer = buffer;
    }
    // the vsync the frame being emulated now is due on, 0 when it isn't paced (the app's upcomingFrameDueNs), for the UI thread's present
    int64_t UpcomingFrameDueNs() const { return UpcomingDueNs.load(std::memory_order_relaxed); }
    // UI thread: waits for a frame or [untilNs]; uses an event, as winpthreads' condvar wakes late.
    bool WaitForFrame(int64_t untilNs);
    // Frame counters at normal speed: total, vsync-locked, timer-run, and the last refreshes per frame.
    struct PacingStats
    {
        uint64_t Frames = 0, Paced = 0, Locked = 0, TimerWithPacing = 0;
        int LastDivisor = 0;
    };
    PacingStats GetPacingStats() const;

    // The time from each frame's start to the next's (ns), but the first after a pause, kept while this is on; for one other thread, which drains them.
    void KeepFrameIntervals(bool enabled);
    size_t DrainFrameIntervals(int64_t* into, size_t room);

    // Parks before frame [frame] for --ui-script; the hold survives Pause() and Resume().
    void HoldAt(melonDS::u32 frame);
    melonDS::u32 HeldAt() const { return Held.load(); }
    // paused, or parked at a hold
    bool IsParked() const { return Paused.load() || Held.load() != kNoFrame; }
    static constexpr melonDS::u32 kNoFrame = 0xFFFFFFFF;

    // Runs [command] on the emulator thread between frames, also while it's paused; any thread
    void Post(std::function<void(Instance&)> command);
    // The same, but it and the commands behind it wait until the game has finished a save it's in the middle of, running on meanwhile, also in a pause.
    void PostAfterSave(std::function<void(Instance&)> command);
    // Asks the thread to leave its frame loop once the game has finished its save; the instance and its last frame stay until Stop()
    void RequestFinish();
    // Whether the thread left its frame loop (a callback said so, RequestFinish() or Stop())
    bool IsFinished() const { return Finished.load(); }
    // Ends the thread and waits for it; the instance is destroyed on it first
    void Stop();
    // Frames per second over the last 30 frames, as the app measures it; 0 until that many ran since the start or a pause
    float GetFps() const { return Fps.load(); }

private:
    void Run(SDL_Window* window, SDL_GLContext context);
    void AddCommand(std::function<void(Instance&)> run, bool isAfterSave);
    void RunCommands();
    // This thread, under Lock: whether something waits for the game to finish the save it's in the middle of. At a --ui-script hold nothing does.
    bool MustFinishSave();
    // the next frame isn't paced: it starts right away and is due at [dueNs] (0: as soon as it's ready)
    void ResetPacing(FramePacingState& pacing, int64_t dueNs);
    // Paces the next frame to the vsync grid if possible, else by the timer.
    void PaceNextFrame(FramePacingState& pacing, melonDS::u32 lines, int64_t workNs, double& frameLimitError, double& lastTick);
    // LanSession::isPacedByHost
    bool IsPacedByHost() const;
    // FramePacingState::schedulePacedFrame and the sleep: false when frames can't be locked to the display, so the caller uses the timer
    bool SchedulePacedFrame(FramePacingState& pacing, int64_t workNs);
    // The timer limiter (addFrameLimitStep): sleeps off the rest of the time [lines] should take at [speed], carrying the error
    void LimitFrame(melonDS::u32 lines, double speed, double& frameLimitError, double& lastTick);

    std::unique_ptr<Instance> Emu;
    // Emu in a DS game, null for another core; set before the thread starts
    MelonDSAndroid::MelonInstance* Ds = nullptr;
    // [Ds]'s, closed before a wait for the thread, as a frame can wait very long for another player; UI thread
    std::shared_ptr<MelonDSAndroid::LanSession> Lan;
    Callbacks Hooks;
    std::thread Handle;

    std::mutex Lock;
    std::condition_variable Wake;
    struct Command { std::function<void(Instance&)> Run; bool IsAfterSave; };
    std::deque<Command> Commands;
    bool FinishRequested = false;
    bool StopRequested = false;
    // the pause waits for the game's save before the thread parks
    bool PauseFinishesSave = false;

    // This thread only. The next frame runs for the game's save alone, so without the frame limiter.
    bool IsFinishingSave = false;
    // Set while something waits for the save, the notice's only while that's more than a pause.
    std::optional<std::chrono::steady_clock::time_point> SaveDeadline, SaveNoticeTime;

    std::atomic_bool Paused = false;
    // A pause or a command waits for the frame to end; set and cleared under Lock
    std::atomic_bool IsFrameAwaited = false;
    std::atomic_bool LimitFps = true;
    std::atomic_bool FastForward = false;
    std::atomic<float> FastForwardSpeed = 0;
    std::atomic_bool GpuSync = false;
    std::atomic_bool Finished = false;
    std::atomic<float> Fps = 0;
    std::atomic<melonDS::u32> HoldFrame = kNoFrame;
    std::atomic<melonDS::u32> Held = kNoFrame;

    std::atomic_bool KeepsIntervals = false;
    FrameSampleRing<2048, 1> Intervals;

    // set by the UI thread, read by this one
    std::atomic<const DisplayVsyncTracker*> Tracker = nullptr;
    std::atomic_bool PacingVsync = false;
    std::atomic_bool PacingBuffer = false;
    // written by this thread: the due vsync of the frame it runs, read by the UI thread's present; the stats, read at the end of the run
    std::atomic<int64_t> UpcomingDueNs = 0;
    std::atomic<uint64_t> StatFrames = 0, StatPaced = 0, StatLocked = 0, StatTimerWithPacing = 0;
    std::atomic<int> StatDivisor = 0;
    // WaitForFrame's: an auto-reset event this thread sets after each frame, and the waiting thread's high-resolution timer (HANDLEs)
    void* FramePushed = nullptr;
    void* FrameWaitTimer = nullptr;
#ifndef _WIN32
    // the same auto-reset event on Linux: set after each frame under PushedLock, cleared by the wait that sees it
    std::mutex PushedLock;
    std::condition_variable PushedSignal;
    bool PushedSet = false;
#endif
};

}
