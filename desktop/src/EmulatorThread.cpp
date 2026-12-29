#include "EmulatorThread.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>

#include "Configuration.h"
#include "EmulatorCore.h"
#include "MelonInstance.h"
#include "MonotonicClock.h"

using namespace melonDS;

namespace Frontend
{

namespace
{

// The app's MAX_SAVE_FINISH_TIME and SAVE_NOTICE_DELAY
constexpr std::chrono::seconds MAX_SAVE_FINISH_TIME(8);
constexpr std::chrono::milliseconds SAVE_NOTICE_DELAY(500);

// the app's getCurrentMillis(), on the clock the vsyncs and the pacer's times are on
double NowMs()
{
    return monotonicNanos() / 1000000.0;
}

// Waits on a high-resolution timer, then spins; plain sleeps oversleep at 15.6 ms and starve audio.
#ifndef _WIN32
// Linux's sleeps are accurate to tens of microseconds: a sleep up to the last half millisecond, then a spin
void SleepUntilMs(double untilMs)
{
    for (;;)
    {
        double left = untilMs - NowMs();
        if (left <= 0)
            return;
        if (left > 0.6)
            std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(left - 0.5));
        else
            std::this_thread::yield();
    }
}
#else
// one per thread, closed when the thread ends (an emulator thread per game)
struct WaitableTimer
{
    HANDLE Handle = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    ~WaitableTimer() { if (Handle) CloseHandle(Handle); }
};

void SleepUntilMs(double untilMs)
{
    static thread_local WaitableTimer waitable;
    HANDLE timer = waitable.Handle;
    for (;;)
    {
        double left = untilMs - NowMs();
        if (left <= 0)
            return;
        if (timer && left > 0.6)
        {
            LARGE_INTEGER due;
            // relative, in 100 ns units
            due.QuadPart = -(LONGLONG)((left - 0.5) * 10000.0);
            if (SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0))
            {
                WaitForSingleObject(timer, INFINITE);
                continue;
            }
        }
        if (!timer && left > 2.0)
            std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(left - 1.5));
        else
            std::this_thread::yield();
    }
}
#endif
}

EmulatorThread::~EmulatorThread()
{
    Stop();
#ifdef _WIN32
    if (FramePushed)
        CloseHandle((HANDLE)FramePushed);
    if (FrameWaitTimer)
        CloseHandle((HANDLE)FrameWaitTimer);
#endif
}

bool EmulatorThread::WaitForFrame(int64_t untilNs)
{
#ifndef _WIN32
    int64_t leftNs = untilNs - monotonicNanos();
    if (leftNs <= 0 || !FramePushed)
        return false;
    std::unique_lock lock(PushedLock);
    bool pushed = PushedSignal.wait_for(lock, std::chrono::nanoseconds(leftNs), [this] { return PushedSet; });
    PushedSet = false;
    return pushed;
#else
    int64_t leftNs = untilNs - monotonicNanos();
    if (leftNs <= 0 || !FramePushed)
        return false;
    if (!FrameWaitTimer)
        FrameWaitTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    // the event with a millisecond timeout when the timer can't be had (older Windows), a millisecond past the deadline at most
    DWORD timeoutMs = (DWORD)(leftNs / 1000000 + 1);
    HANDLE handles[2] = {(HANDLE)FramePushed, (HANDLE)FrameWaitTimer};
    LARGE_INTEGER due;
    // relative, in 100 ns units
    due.QuadPart = -std::max<LONGLONG>(leftNs / 100, 1);
    bool timed = FrameWaitTimer && SetWaitableTimerEx((HANDLE)FrameWaitTimer, &due, 0, nullptr, nullptr, nullptr, 0);
    DWORD result = WaitForMultipleObjects(timed ? 2 : 1, handles, FALSE, timed ? timeoutMs + 1 : timeoutMs);
    if (timed && result != WAIT_OBJECT_0 + 1)
        CancelWaitableTimer((HANDLE)FrameWaitTimer);
    return result == WAIT_OBJECT_0;
#endif
}

void EmulatorThread::Start(SDL_Window* window, SDL_GLContext context, std::unique_ptr<Instance> instance, MelonDSAndroid::MelonInstance* ds,
    Callbacks callbacks)
{
    // a thread that ran before is done (Stop() joined it): its state goes back to a fresh one
    if (Handle.joinable())
        Handle.join();
    // auto-reset, set after each frame (WaitForFrame)
    if (!FramePushed)
#ifdef _WIN32
        FramePushed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
#else
        FramePushed = &PushedSet; // only marks the event as made
#endif
    {
        std::lock_guard guard(Lock);
        Commands.clear();
        FinishRequested = false;
        StopRequested = false;
        PauseFinishesSave = false;
    }
    IsFinishingSave = false;
    SaveDeadline.reset();
    SaveNoticeTime.reset();
    Paused = false;
    FastForward = false;
    Finished = false;
    Fps = 0;
    HoldFrame = kNoFrame;
    Held = kNoFrame;
    Emu = std::move(instance);
    Ds = ds;
    Lan = ds ? ds->getLanSession() : nullptr;
    IsFrameAwaited = false;
    if (Lan)
        Lan->setFrameAwaited([this] { return IsFrameAwaited.load(); });
    Hooks = std::move(callbacks);
    Handle = std::thread([this, window, context] { Run(window, context); });
}

void EmulatorThread::Pause(bool finishSave)
{
    std::lock_guard guard(Lock);
    // a second pause doesn't wake a parked thread
    PauseFinishesSave = finishSave && (!Paused || PauseFinishesSave);
    Paused = true;
    IsFrameAwaited = true;
}

void EmulatorThread::Resume()
{
    {
        std::lock_guard guard(Lock);
        Paused = false;
    }
    Wake.notify_all();
}

void EmulatorThread::KeepFrameIntervals(bool enabled)
{
    // what an earlier run left is old, and this is the thread that drains them
    if (enabled)
        Intervals.discardAll();
    KeepsIntervals = enabled;
}

size_t EmulatorThread::DrainFrameIntervals(int64_t* into, size_t room)
{
    size_t count = Intervals.drain(room, [into](const int64_t* source, size_t offset, size_t length) { std::copy_n(source, length, into + offset); });
    // a full buffer may have left some behind, so the next drain starts from the newest
    if (count == room)
        Intervals.discardAll();
    return count;
}

void EmulatorThread::HoldAt(u32 frame)
{
    {
        std::lock_guard guard(Lock);
        HoldFrame = frame;
        // a hold it's parked at now lets go, so it runs on to the new one
        Held = kNoFrame;
    }
    Wake.notify_all();
}

void EmulatorThread::Post(std::function<void(Instance&)> command)
{
    AddCommand(std::move(command), false);
}

void EmulatorThread::PostAfterSave(std::function<void(Instance&)> command)
{
    AddCommand(std::move(command), true);
}

void EmulatorThread::AddCommand(std::function<void(Instance&)> run, bool isAfterSave)
{
    {
        std::lock_guard guard(Lock);
        Commands.push_back({std::move(run), isAfterSave});
        IsFrameAwaited = true;
    }
    Wake.notify_all();
}

void EmulatorThread::RequestFinish()
{
    if (Lan)
        Lan->close();
    {
        std::lock_guard guard(Lock);
        FinishRequested = true;
    }
    Wake.notify_all();
}

void EmulatorThread::Stop()
{
    if (Lan)
        Lan->close();
    {
        std::lock_guard guard(Lock);
        FinishRequested = true;
        StopRequested = true;
    }
    Wake.notify_all();
    if (Handle.joinable())
        Handle.join();
}

void EmulatorThread::RunCommands()
{
    std::unique_lock lock(Lock);
    while (!Commands.empty() && !(Commands.front().IsAfterSave && MustFinishSave()))
    {
        std::function<void(Instance&)> run = std::move(Commands.front().Run);
        Commands.pop_front();
        lock.unlock();
        run(*Emu);
        // what it holds may post in its destructor
        run = nullptr;
        lock.lock();
    }
}

bool EmulatorThread::MustFinishSave()
{
    bool isAsked = FinishRequested || (!Commands.empty() && Commands.front().IsAfterSave);
    if (StopRequested || Finished || Held != kNoFrame || !(isAsked || (Paused && PauseFinishesSave)))
    {
        SaveDeadline.reset();
        SaveNoticeTime.reset();
        return false;
    }
    auto now = std::chrono::steady_clock::now();
    if (!SaveDeadline)
        SaveDeadline = now + MAX_SAVE_FINISH_TIME;
    if (!isAsked)
        SaveNoticeTime.reset();
    else if (!SaveNoticeTime)
        SaveNoticeTime = now + SAVE_NOTICE_DELAY;
    return Emu->isSaving() && now < *SaveDeadline;
}

EmulatorThread::PacingStats EmulatorThread::GetPacingStats() const
{
    PacingStats stats;
    stats.Frames = StatFrames.load();
    stats.Paced = StatPaced.load();
    stats.Locked = StatLocked.load();
    stats.TimerWithPacing = StatTimerWithPacing.load();
    stats.LastDivisor = StatDivisor.load();
    return stats;
}

void EmulatorThread::ResetPacing(FramePacingState& pacing, int64_t dueNs)
{
    pacing.reset(dueNs);
    UpcomingDueNs.store(dueNs, std::memory_order_relaxed);
}

// Then a frame starts right away, as the DS itself waits for the host, and only its vsync is planned
bool EmulatorThread::IsPacedByHost() const
{
    return Lan && Lan->isPacedByHost();
}

bool EmulatorThread::SchedulePacedFrame(FramePacingState& pacing, int64_t workNs)
{
    const DisplayVsyncTracker* tracker = Tracker.load(std::memory_order_acquire);
    if (!tracker)
        return false;
    int64_t lastVsyncNs = tracker->getLastVsyncNs();
    int64_t refreshPeriodNs = tracker->getRefreshPeriodNs();
    int64_t currentNs = monotonicNanos();
    int64_t startNs = 0;
    if (!pacing.schedulePacedFrame(currentNs, lastVsyncNs, refreshPeriodNs, workNs, PacingBuffer.load(std::memory_order_relaxed), startNs))
        return false;

    // Published before sleeping so that the UI thread knows whether this frame can still be due on the vsync it's presenting
    UpcomingDueNs.store(pacing.nextFrameDueNs, std::memory_order_relaxed);
    if (startNs > currentNs && !IsPacedByHost())
        SleepUntilMs(startNs / 1000000.0);
    return true;
}

void EmulatorThread::PaceNextFrame(FramePacingState& pacing, u32 lines, int64_t workNs, double& frameLimitError, double& lastTick)
{
    // Lock the next frame's start to the display's vsync grid if possible, otherwise fall back to the timer
    bool isFpsLimited = LimitFps.load(std::memory_order_relaxed) && !IsFinishingSave;
    bool isFastForward = FastForward.load(std::memory_order_relaxed);
    bool isNormalSpeed = isFpsLimited && !isFastForward;
    bool wantsPacing = isNormalSpeed && PacingVsync.load(std::memory_order_relaxed);
    bool isPaced = wantsPacing && SchedulePacedFrame(pacing, workNs);
    if (isNormalSpeed)
    {
        StatFrames.fetch_add(1, std::memory_order_relaxed);
        if (isPaced)
        {
            StatPaced.fetch_add(1, std::memory_order_relaxed);
            if (pacing.isNextFrameLocked)
                StatLocked.fetch_add(1, std::memory_order_relaxed);
            StatDivisor.store(pacing.nextFrameDivisor, std::memory_order_relaxed);
        }
        else if (wantsPacing)
            StatTimerWithPacing.fetch_add(1, std::memory_order_relaxed);
    }
    if (isPaced)
    {
        // Start the timer limiter from scratch if pacing stops
        frameLimitError = 0;
        lastTick = NowMs();
        return;
    }

    // The first frame after pacing stops is kept behind a buffered frame that may still be queued, and later ones are presented right away
    ResetPacing(pacing, pacing.framePacer.unlockFromRunning());
    // fast forward at its speed, or as fast as it can (the app's applyFastForwardPacing)
    float ffSpeed = FastForwardSpeed.load();
    if (isFpsLimited && !IsPacedByHost() && (!isFastForward || ffSpeed > 0))
        LimitFrame(lines, isFastForward ? ffSpeed : 1.0, frameLimitError, lastTick);
    else
    {
        frameLimitError = 0;
        lastTick = NowMs();
    }
}

void EmulatorThread::LimitFrame(u32 lines, double speed, double& frameLimitError, double& lastTick)
{
    double currentTick = NowMs();
    double delay = currentTick - lastTick;
    double frameTimeStep = (double)lines / ((double)Emu->getTargetFps() * Emu->getLinesPerFrame()) * 1000.0 / speed;
    addFrameLimitStep(frameLimitError, frameTimeStep, delay);

    // On any error over 0, where the app's runTimerLimiter sleeps only from half a millisecond on (round)
    if (frameLimitError > 0)
    {
        SleepUntilMs(currentTick + frameLimitError);
        double timeAfterSleep = NowMs();
        frameLimitError -= timeAfterSleep - currentTick;
        currentTick = timeAfterSleep;
    }
    lastTick = currentTick;
}

void EmulatorThread::Run(SDL_Window* window, SDL_GLContext context)
{
    SDL_GL_MakeCurrent(window, context);
    Emu->start();
    bool running = !Hooks.OnStart || Hooks.OnStart(*Emu);

    u32 frame = 0;
    double lastTick = NowMs();
    double lastMeasureFpsTick = lastTick;
    double frameLimitError = 0;
    int observedFrames = 0;
    bool isFirstAfterPause = true;
    FramePacingState pacing;
    ResetPacing(pacing, 0);

    while (running)
    {
        // Between frames: the posted commands, and the pause, during which commands still run
        bool hasWaited = false;
        for (;;)
        {
            RunCommands();
            std::unique_lock lock(Lock);
            IsFinishingSave = MustFinishSave();
            if (IsFinishingSave)
                break;
            // its wait is over
            PauseFinishesSave = false;
            if (FinishRequested)
            {
                running = false;
                break;
            }
            bool parked = Paused || Held != kNoFrame;
            if (!parked && Commands.empty())
            {
                IsFrameAwaited = false;
                break;
            }
            if (parked && Commands.empty())
            {
                // nothing waits for the save anymore
                SaveDeadline.reset();
                SaveNoticeTime.reset();
                // As the app does when it parks: the scripts' storage, the last rewind capture's screenshot and the Vulkan pipelines, before waiting; and a GBA save
                lock.unlock();
                Emu->getLuaEngine().flushStorage();
                Emu->finishRewindScreenshot(true);
                Emu->writePendingGameSave();
                if (Ds)
                    Ds->savePipelineCache();
                lock.lock();
                auto woken = [this] { return FinishRequested || (!Paused && Held == kNoFrame) || !Commands.empty(); };
                if (!Hooks.OnIdle)
                    Wake.wait(lock, woken);
                // the idle hook between timed waits; a wake ends the wait as before, so the pacing after a resume is the same
                while (Hooks.OnIdle && !Wake.wait_for(lock, std::chrono::milliseconds(IDLE_INTERVAL_MS), woken))
                {
                    lock.unlock();
                    Hooks.OnIdle(*Emu);
                    lock.lock();
                }
                hasWaited = true;
            }
        }
        if (!running)
            break;
        if (IsFinishingSave && SaveNoticeTime && std::chrono::steady_clock::now() >= *SaveNoticeTime)
        {
            SaveNoticeTime = std::chrono::steady_clock::time_point::max();
            if (Hooks.OnLongSave)
                Hooks.OnLongSave();
        }
        // here, as a command posted just before the resume can end the wait too
        if (hasWaited)
        {
            frameLimitError = 0;
            lastTick = NowMs();
            isFirstAfterPause = true;
            // the pause isn't part of the frame rate
            observedFrames = 0;
            lastMeasureFpsTick = lastTick;
            Fps = 0;
            // The first frame after a pause starts right away, off the vsync grid, and pacing re-syncs after it
            pacing.framePacer.unlock();
            ResetPacing(pacing, 0);
        }

        // --ui-script's frame step: parked before this frame, until a Resume()
        if (frame == HoldFrame.load())
        {
            std::lock_guard guard(Lock);
            HoldFrame = kNoFrame;
            Held = frame;
            continue;
        }

        if (Hooks.BeforeFrame && !Hooks.BeforeFrame(*Emu, frame))
            break;

        auto frameStart = std::chrono::steady_clock::now();
        u32 lines = Emu->runFrame(pacing.nextFrameDueNs);
        // the frame's in the queue: a present waiting for it goes on
        if (FramePushed)
        {
#ifdef _WIN32
            SetEvent((HANDLE)FramePushed);
#else
            {
                std::lock_guard pushedGuard(PushedLock);
                PushedSet = true;
            }
            PushedSignal.notify_one();
#endif
        }
        if (GpuSync)
            glFinish();
        auto workTime = std::chrono::steady_clock::now() - frameStart;
        double workMs = std::chrono::duration<double, std::milli>(workTime).count();
        if (Hooks.AfterFrame)
            Hooks.AfterFrame(*Emu, frame, lines, workMs);
        frame++;

        int64_t workNs = std::chrono::nanoseconds(workTime).count();
        // the auto mode only follows frames paced at normal speed
        bool isSteady = LimitFps.load(std::memory_order_relaxed) && !FastForward.load(std::memory_order_relaxed) && !isFirstAfterPause && !IsFinishingSave;
        if (Ds)
            Ds->updateAdaptive3D(Ds->getFrameWorkNs(workNs), 1'000'000'000 / EMULATOR_TARGET_FPS, isSteady);

        double frameTick = lastTick;
        PaceNextFrame(pacing, lines, IsPacedByHost() ? workNs - Lan->getFrameWaitTime().count() : workNs, frameLimitError, lastTick);
        if (KeepsIntervals.load(std::memory_order_relaxed) && !isFirstAfterPause) [[unlikely]]
            Intervals.push({(int64_t)((lastTick - frameTick) * 1e6)});
        isFirstAfterPause = false;

        if (++observedFrames >= 30)
        {
            Fps = (float)(observedFrames * 1000.0 / (lastTick - lastMeasureFpsTick));
            lastMeasureFpsTick = lastTick;
            observedFrames = 0;
        }
    }

    // The instance and its last frame stay for the UI thread (the final screenshots) until Stop(); commands posted meanwhile still run
    UpcomingDueNs.store(0, std::memory_order_relaxed);
    Finished = true;
    for (;;)
    {
        RunCommands();
        std::unique_lock lock(Lock);
        if (StopRequested)
            break;
        Wake.wait(lock, [this] { return StopRequested || !Commands.empty(); });
    }

    if (Hooks.OnStop)
        Hooks.OnStop(*Emu);
    // Both with the context current: stop() frees the renderer's GL objects, the reset the frame queue's textures
    Emu->stop();
    Emu.reset();
    SDL_GL_MakeCurrent(window, nullptr);
}

}
