#include "EmulatorThread.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <ctime>
#include <pthread.h>
#include <unistd.h>
#ifdef __aarch64__
#include <asm/hwcap.h>
#include <sys/auxv.h>
#endif
#include <MelonDS.h>
#include <MelonDSAudio.h>
#include "AndroidMelonEventMessenger.h"
#include "EmulatorMessageQueueJNI.h"
#include "LanSession.h"
#include "MelonDSAndroidInterface.h"
#include "PerfJNI.h"
#include "ThreadPlacement.h"
#include "performancehint/ThreadSafePerformanceHintSession.h"
#include "performancehint/PerformanceHintManagerFactory.h"
#include "debug/AudioDiagnostics.h"
#include "debug/DebugLog.h"
#include "renderer/FramePacing.h"
#include "MelonLog.h"
#include "MonotonicClock.h"
#ifdef MELONADE_DEBUG_TOOLS
#include <cstring>
#include <sched.h>
#include <sys/system_properties.h>
#include "debug/DebugProperties.h"
#endif
#include "perf/PgoDump.h"

void* emulate(void*);

static pthread_t emuThread;
// Static and never destroyed, so a thread that locks them while a stop runs never finds them gone
static pthread_mutex_t emuThreadMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t emuThreadCond = PTHREAD_COND_INITIALIZER;

// Atomic because a launch or a stop writes it and other threads read it; paused and stop change only under emuThreadMutex.
static std::atomic_bool started = false;
static bool stop;
static std::atomic_bool paused = false;
static std::atomic_bool isThreadReallyPaused = false;
// While a pause waits for the end of the game's save, until finishSaveDeadline; both under emuThreadMutex.
static bool isFinishingSave = false;
static std::chrono::steady_clock::time_point finishSaveDeadline;
// The game's longest saves take several seconds, and Android freezes an app about 10 s after the player left it
static constexpr std::chrono::seconds MAX_SAVE_FINISH_TIME(8);
// When the player is told that a load, a rewind, a reset or an exit waits for the save; max() when none does or he was told. Under emuThreadMutex.
static std::chrono::steady_clock::time_point saveNoticeTime = std::chrono::steady_clock::time_point::max();
static constexpr std::chrono::milliseconds SAVE_NOTICE_DELAY(500);
static int observedFrames = 0;
static float fps = 0;
static std::atomic_int targetFps = 0;
static std::atomic<float> fastForwardSpeedMultiplier = 0.0f;
static std::atomic_bool limitFps = true;
static std::atomic_bool isFastForwardEnabled = false;

// The running core's frame rate without fast-forward; the DS value until the first core starts, so early readers never see 0
static std::atomic_int coreTargetFps = EMULATOR_TARGET_FPS;

static int64_t getTargetFrameDurationNs()
{
    return 1000000000LL / coreTargetFps.load(std::memory_order_relaxed);
}

static const int64_t FRAME_DURATION_1000FPS_NS = 1000000; // Frame time while fast-forward is on
// sleepUntilPrecisely(): the first wake-up before the time, longer than a core's slowest one, and the last part it spins
static const int64_t PRECISE_SLEEP_WAKE_NS = 1500000;
static const int64_t PRECISE_SLEEP_SPIN_NS = 200000;
// Without a performance hint session: how long before a paced frame the thread stops sleeping, which keeps the CPU's clock up
static const int64_t CLOCK_HOLD_NS = 4000000;
static ThreadSafePerformanceHintSession* performanceHintSession = nullptr;

// The perf frame sample's flags; must match MelonEmulator.PERF_FRAME_*
static const int64_t PERF_FRAME_FLAG_FAST_FORWARD = 1;
static const int64_t PERF_FRAME_FLAG_AFTER_PAUSE = 2;
// The frame's start was locked to the display's vsync grid (locked frames also store their refresh divisor N in the flags)
static const int64_t PERF_FRAME_FLAG_PACING_LOCKED = 4;
// The audio buffer was full after the frame, so some of its samples were dropped
static const int64_t PERF_FRAME_FLAG_AUDIO_BUFFER_FULL = 8;
static const int PERF_FRAME_PACING_DIVISOR_SHIFT = 8;

// Vsync timestamps come from the render thread's vsync callback; the emulator and render threads use them to pace and pick frames.
static DisplayVsyncTracker displayVsyncTracker;
static std::atomic_bool isFramePacingEnabled = false;
static std::atomic_bool isFramePacingBufferEnabled = false;
// Due vsync of the running frame, or 0 if unpaced, so the render thread knows whether to wait.
static std::atomic<int64_t> upcomingFrameDueNs = 0;

void EmulatorThread::setPacingSettings(float speedMultiplier, bool isVsyncPacingEnabled, bool isBufferEnabled)
{
    fastForwardSpeedMultiplier = speedMultiplier;
    isFramePacingEnabled = isVsyncPacingEnabled;
    isFramePacingBufferEnabled = isBufferEnabled;
}

/** Under emuThreadMutex. */
static void endSaveFinish()
{
    isFinishingSave = false;
    saveNoticeTime = std::chrono::steady_clock::time_point::max();
}

void EmulatorThread::clearPause()
{
    pthread_mutex_lock(&emuThreadMutex);
    paused = false;
    pthread_mutex_unlock(&emuThreadMutex);
}

void EmulatorThread::start()
{
    pthread_mutex_lock(&emuThreadMutex);
    stop = false;
    isThreadReallyPaused = false;
    endSaveFinish();
    pthread_mutex_unlock(&emuThreadMutex);
    limitFps = true;
    coreTargetFps = MelonDSAndroid::getTargetFps();
    targetFps = coreTargetFps.load();
    isFastForwardEnabled = false;
    MelonDSAndroid::setAudioFastForwardActive(false);

    // Else a frame that waits for a paused host would hold up a pause, a state save, a reset or a stop
    if (auto session = MelonDSAndroid::getLanSession())
        session->setFrameAwaited([] { return paused.load(); });

    pthread_create(&emuThread, NULL, emulate, NULL);
    pthread_setname_np(emuThread, "EmulatorThread");

    started = true;
}

void EmulatorThread::onDisplayVsync(int64_t vsyncTimeNs)
{
    displayVsyncTracker.onVsync(vsyncTimeNs);
}

int64_t EmulatorThread::getRefreshPeriodNs()
{
    return displayVsyncTracker.getRefreshPeriodNs();
}

int64_t EmulatorThread::getUpcomingFrameDueNs()
{
    return upcomingFrameDueNs.load(std::memory_order_relaxed);
}

bool EmulatorThread::isParked()
{
    return started && paused && isThreadReallyPaused;
}

bool EmulatorThread::isPaused()
{
    return started && paused;
}

bool EmulatorThread::isFastForwarding()
{
    return isFastForwardEnabled;
}

float EmulatorThread::getFps()
{
    return fps;
}

void EmulatorThread::pause(bool finishSave)
{
    pthread_mutex_lock(&emuThreadMutex);
    if (!stop) {
        paused = true;
        // A second pause doesn't start the time over; a parked thread looks at the save again, as a state save parks it in the middle of one
        if (finishSave && !isFinishingSave) {
            isFinishingSave = true;
            finishSaveDeadline = std::chrono::steady_clock::now() + MAX_SAVE_FINISH_TIME;
            pthread_cond_broadcast(&emuThreadCond);
        } else if (!finishSave) {
            endSaveFinish();
        }
    }
    pthread_mutex_unlock(&emuThreadMutex);

    // Not while a game loads, which makes the save writers
    if (finishSave && started)
        MelonDSAndroid::setSavesHurriedByPause(true);

    MelonDSAndroid::pause();
}

void EmulatorThread::resume()
{
    pthread_mutex_lock(&emuThreadMutex);
    if (!stop) {
        // Safe only while the emulator thread is parked in its pause wait, which it cannot leave while we hold the mutex.
        if (started && paused && isThreadReallyPaused) {
            MelonDSAndroid::syncDateTimeToDevice();
        }

        paused = false;
        endSaveFinish();
        pthread_cond_broadcast(&emuThreadCond);
    }
    pthread_mutex_unlock(&emuThreadMutex);

    if (started)
        MelonDSAndroid::setSavesHurriedByPause(false);
    MelonDSAndroid::resume();
}

/** Under emuThreadMutex: a stop or a resume ends the wait with no park. */
static void waitUntilParked()
{
    if (isFinishingSave)
        saveNoticeTime = std::chrono::steady_clock::now() + SAVE_NOTICE_DELAY;
    while (started && paused && (!isThreadReallyPaused || isFinishingSave))
        pthread_cond_wait(&emuThreadCond, &emuThreadMutex);
}

bool EmulatorThread::pauseAndWait(bool& wasPaused, bool finishSave)
{
    if (!started)
        return false;

    pthread_mutex_lock(&emuThreadMutex);
    if (stop) {
        pthread_mutex_unlock(&emuThreadMutex);
        return false;
    }
    wasPaused = paused;
    pthread_mutex_unlock(&emuThreadMutex);

    pause(finishSave);

    // A park holds until the caller resumes, since all callers run on EmulatorControl
    pthread_mutex_lock(&emuThreadMutex);
    waitUntilParked();
    bool isParked = started && paused && isThreadReallyPaused;
    pthread_mutex_unlock(&emuThreadMutex);

    return isParked;
}

void EmulatorThread::waitForPark()
{
    pthread_mutex_lock(&emuThreadMutex);
    waitUntilParked();
    pthread_mutex_unlock(&emuThreadMutex);
}

void EmulatorThread::stopAndJoin()
{
    if (started)
    {
        bool wasPaused = false;
        // The thread stops below, whatever ended the wait
        (void) pauseAndWait(wasPaused, true);

        pthread_mutex_lock(&emuThreadMutex);
        stop = true;
        paused = false;
        started = false;
        pthread_cond_broadcast(&emuThreadCond);
        pthread_mutex_unlock(&emuThreadMutex);

        pthread_join(emuThread, NULL);
    }
}

/** Sets the frame limiter, audio and perf hint for fast-forward; pacing changes before audio, which trims after this frame. */
static void applyFastForwardPacing(bool enabled, float speedMultiplier)
{
    if (enabled) {
        limitFps = speedMultiplier > 0;
        targetFps = (int) (coreTargetFps.load() * speedMultiplier);
    } else {
        limitFps = true;
        targetFps = coreTargetFps.load();
    }
    MelonDSAndroid::setAudioFastForwardActive(enabled, speedMultiplier);

    if (performanceHintSession != nullptr) {
        if (!enabled) {
            performanceHintSession->updateTargetWorkDuration(getTargetFrameDurationNs());
        } else if (speedMultiplier > 0) {
            auto frameDurationNs = static_cast<int64_t>(getTargetFrameDurationNs() / speedMultiplier);
            performanceHintSession->updateTargetWorkDuration(frameDurationNs);
        } else {
            performanceHintSession->updateTargetWorkDuration(FRAME_DURATION_1000FPS_NS);
        }
    }
}

void EmulatorThread::setFastForward(bool enabled)
{
    isFastForwardEnabled = enabled;
    applyFastForwardPacing(enabled, fastForwardSpeedMultiplier);
}

void EmulatorThread::reapplyFastForward(float speedMultiplier)
{
    if (isFastForwardEnabled)
        applyFastForwardPacing(true, speedMultiplier);
}

static double getCurrentMillis() {
    return monotonicNanos() / 1000000.0;
}

/** The next frame is unpaced: it starts now and is due at [dueNs] (0 means as soon as ready). */
static void resetPacing(FramePacingState& pacing, int64_t dueNs)
{
    pacing.reset(dueNs);
    upcomingFrameDueNs.store(dueNs, std::memory_order_relaxed);
}

/** For the timer fallback: the first frame after pacing stops stays behind a buffered frame, later ones present at once. */
static void unlockPacingFromRunning(FramePacingState& pacing)
{
    resetPacing(pacing, pacing.framePacer.unlockFromRunning());
}

static void sleepUntil(int64_t timeNs)
{
    timespec wakeUpTime = {
        .tv_sec = (time_t) (timeNs / 1000000000LL),
        .tv_nsec = (long) (timeNs % 1000000000LL),
    };
    // A signal ends the sleep early, which would leave sleepUntilPrecisely() spinning for the rest
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &wakeUpTime, nullptr) == EINTR) {}
}

/** Whether waitForTimerEvents() works here: the kernel must run the CPU timer's event stream, which ends each wfe within 0.1 to 0.2 ms. */
static bool hasTimerEvents()
{
#ifdef __aarch64__
    return (getauxval(AT_HWCAP) & HWCAP_EVTSTRM) != 0;
#else
    return false;
#endif
}

/** Waits until about [timeNs] with the core's clock stopped between timer events; the kernel counts the thread as running. */
static void waitForTimerEvents(int64_t timeNs)
{
#ifdef __aarch64__
    while (monotonicNanos() < timeNs)
        __asm__ volatile("wfe");
#endif
}

/** Sleeps until [timeNs] and spins the last part. A core in deep sleep wakes up to about 1 ms late, so the sleep ends early: by a second, short sleep, or with [isClockHeld] by a longer wait that counts as CPU load. */
static void sleepUntilPrecisely(int64_t timeNs, bool isClockHeld)
{
    if (isClockHeld)
    {
        sleepUntil(timeNs - CLOCK_HOLD_NS);
        waitForTimerEvents(timeNs - PRECISE_SLEEP_SPIN_NS);
        while (monotonicNanos() < timeNs) {}
        return;
    }
    sleepUntil(timeNs - PRECISE_SLEEP_WAKE_NS);
    sleepUntil(timeNs - PRECISE_SLEEP_SPIN_NS);
    while (monotonicNanos() < timeNs) {}
}

/** Locks the next frame start to the vsync grid, [startLeadNs] before its point, and sleeps until it unless [isPacedByHost]; false when frames cannot be locked. */
static bool schedulePacedFrame(FramePacingState& pacing, int64_t workNs, int64_t startLeadNs, bool isClockHeld, bool isPacedByHost, double& currentTick, double& sleepDuration)
{
    int64_t lastVsyncNs = displayVsyncTracker.getLastVsyncNs();
    int64_t refreshPeriodNs = displayVsyncTracker.getRefreshPeriodNs();
    int64_t currentNs = monotonicNanos();
    bool isBufferEnabled = isFramePacingBufferEnabled.load(std::memory_order_relaxed);
    int64_t nextFrameStartNs = 0;
    if (!pacing.schedulePacedFrame(currentNs, lastVsyncNs, refreshPeriodNs, workNs, isBufferEnabled, nextFrameStartNs))
        return false;

    // Published before sleeping so that the render thread knows whether this frame can still be due on the vsync it's presenting
    upcomingFrameDueNs.store(pacing.nextFrameDueNs, std::memory_order_relaxed);

    nextFrameStartNs -= startLeadNs;
    if (nextFrameStartNs > currentNs && !isPacedByHost)
    {
        sleepUntilPrecisely(nextFrameStartNs, isClockHeld);
        double timeAfterSleep = getCurrentMillis();
        sleepDuration = timeAfterSleep - currentTick;
        currentTick = timeAfterSleep;
    }

    return true;
}

/** Timer limiter for unpaced frames: sleeps off the time the [nLines] of a [linesPerFrame] frame should take and returns how long it slept. */
static double runTimerLimiter(double& frameLimitError, u32 nLines, double linesPerFrame, double delay, double& currentTick)
{
    double sleepDuration = 0;
    double frameTimeStep = (double) nLines / ((float) targetFps.load(std::memory_order_relaxed) * linesPerFrame) * 1000.0;
    addFrameLimitStep(frameLimitError, frameTimeStep, delay);

    // From half a millisecond on, where the desktop's LimitFrame sleeps on any error over 0
    if (round(frameLimitError) > 0.0)
    {
        timespec sleepTime = {
            .tv_sec = 0,
            .tv_nsec = (long) (frameLimitError * 1000000),
        };
        clock_nanosleep(CLOCK_MONOTONIC, 0, &sleepTime, nullptr);
        double timeAfterSleep = getCurrentMillis();
        sleepDuration = timeAfterSleep - currentTick;
        frameLimitError -= timeAfterSleep - currentTick;
        currentTick = timeAfterSleep;
    }

    return sleepDuration;
}

/** Records the frame that just ran for the perf logger (times in ms, vsync lock and refresh divisor). */
static void pushPerfSample(double frameBeginTick, double frameEndTick, int64_t workNs, double sleepDuration, u32 nLines, bool isFirstFrameAfterPause, bool isFrameLocked, int frameDivisor, const AudioDiagnostics::FrameSample& audioSample)
{
    int64_t flags = (isFastForwardEnabled.load(std::memory_order_relaxed) ? PERF_FRAME_FLAG_FAST_FORWARD : 0) | (isFirstFrameAfterPause ? PERF_FRAME_FLAG_AFTER_PAUSE : 0);
    if (isFrameLocked)
        flags |= PERF_FRAME_FLAG_PACING_LOCKED | ((int64_t) frameDivisor << PERF_FRAME_PACING_DIVISOR_SHIFT);
    if (audioSample.isBufferFull)
        flags |= PERF_FRAME_FLAG_AUDIO_BUFFER_FULL;

    const int64_t sample[PERF_FRAME_SAMPLE_FIELDS] = {
        (int64_t) (frameEndTick * 1000000.0),
        workNs,
        (int64_t) (sleepDuration * 1000000.0),
        (int64_t) ((frameEndTick - frameBeginTick) * 1000000.0),
        (int64_t) nLines,
        flags,
        audioSample.fill,
        audioSample.silenceFrames,
        audioSample.skewPpm,
        audioSample.achievedSpeedMilli,
    };
    PerfJNI::pushFrameSample(sample);
}

#ifdef MELONADE_DEBUG_TOOLS
/** Debug builds only: pins [tid] to the CPUs in the debug.melonade.[property] switch; returns whether it did. */
static bool debugPinThreadToCpus(const char* property, pid_t tid, const char* threadName)
{
    char value[PROP_VALUE_MAX];
    if (!DebugProperties::read(property, value))
        return false;

    cpu_set_t cpus;
    CPU_ZERO(&cpus);
    unsigned long long mask = 0;
    const char* cursor = value;
    for (;;)
    {
        char* end;
        long cpu = strtol(cursor, &end, 10);
        if (end == cursor || cpu < 0 || cpu >= CPU_SETSIZE || (*end != ',' && *end != '\0'))
        {
            LOG_WARN(LOG_TAG_DEBUG, "%s=\"%s\" isn't a list of CPU ids, %s not pinned", property, value, threadName);
            return false;
        }
        CPU_SET(cpu, &cpus);
        if (cpu < 64)
            mask |= 1ull << cpu;
        if (*end == '\0')
            break;
        cursor = end + 1;
    }

    if (sched_setaffinity(tid, sizeof(cpus), &cpus) != 0)
    {
        LOG_WARN(LOG_TAG_DEBUG, "couldn't pin %s (tid %d) to CPUs %s (mask 0x%llx): %s", threadName, tid, value, mask, strerror(errno));
        return false;
    }
    LOG_INFO(LOG_TAG_DEBUG, "pinned %s (tid %d) to CPUs %s (mask 0x%llx)", threadName, tid, value, mask);
    return true;
}

/** Lets a thread run on every CPU again, undoing the mask inherited from a pinned emulator thread. */
static void debugUnpinThread(pid_t tid, const char* threadName)
{
    cpu_set_t cpus;
    CPU_ZERO(&cpus);
    long cpuCount = sysconf(_SC_NPROCESSORS_CONF);
    for (long cpu = 0; cpu < cpuCount && cpu < CPU_SETSIZE; cpu++)
        CPU_SET(cpu, &cpus);

    if (sched_setaffinity(tid, sizeof(cpus), &cpus) != 0)
        LOG_WARN(LOG_TAG_DEBUG, "couldn't reset %s (tid %d) to all %ld CPUs: %s", threadName, tid, cpuCount, strerror(errno));
    else
        LOG_INFO(LOG_TAG_DEBUG, "reset %s (tid %d) to all %ld CPUs (it inherited the emulator thread's mask)", threadName, tid, cpuCount);
}

/** Debug builds only: adds the frame's capture readback stats to [captureStatsSum] and logs them every 300 frames that had any. */
static void logCaptureStats(MelonDSAndroid::CaptureStats& captureStatsSum, int& captureStatsFrames)
{
    MelonDSAndroid::CaptureStats captureStats;
    MelonDSAndroid::takeCaptureStats(captureStats);
    captureStatsSum.maps += captureStats.maps;
    captureStatsSum.waitNs += captureStats.waitNs;
    captureStatsSum.spinNs += captureStats.spinNs;
    captureStatsSum.spanNs += captureStats.spanNs;
    if (++captureStatsFrames == 300)
    {
        if (captureStatsSum.maps > 0)
            LOG_INFO_QUEUED(LOG_TAG_DEBUG, "CAPWAIT frames=%d maps=%lld wait_ms_f=%.3f spin_ms_f=%.3f span_ms_map=%.3f",
                                captureStatsFrames, (long long) captureStatsSum.maps, captureStatsSum.waitNs / 1e6 / captureStatsFrames,
                                captureStatsSum.spinNs / 1e6 / captureStatsFrames, captureStatsSum.spanNs / 1e6 / captureStatsSum.maps);
        captureStatsSum = {};
        captureStatsFrames = 0;
    }
}
#endif

/** Emulator thread, under emuThreadMutex: whether a pause still waits, as the game is in the middle of a save that would stay a half one in its file; ends the wait otherwise. */
static bool isSaveUnfinished()
{
    if (isFinishingSave && (!MelonDSAndroid::isSaving() || std::chrono::steady_clock::now() >= finishSaveDeadline))
        endSaveFinish();
    return isFinishingSave;
}

/** Parks the thread between frames while it is paused; false when it stops. [isRunningOn]: the next frame runs in a pause, for the game to finish its save. */
static bool parkWhilePaused(FramePacingState& pacing, double& frameLimitError, double& lastTick, bool& isFirstFrameAfterPause, bool& isRunningOn)
{
    isRunningOn = false;
    pthread_mutex_lock(&emuThreadMutex);
    if (paused && !stop && isSaveUnfinished()) {
        isRunningOn = true;
        bool isNoticeDue = std::chrono::steady_clock::now() >= saveNoticeTime;
        if (isNoticeDue)
            saveNoticeTime = std::chrono::steady_clock::time_point::max();
        pthread_mutex_unlock(&emuThreadMutex);
        if (isNoticeDue)
            MelonDSAndroid::fireEmulatorEvent(AndroidMelonEventMessenger::EVENT_SAVE_FINISHING);
        return true;
    }
    if (paused && !stop) {
        // Snapshot Lua storage and copy the screenshot outside the mutex so a resume does not wait.
        pthread_mutex_unlock(&emuThreadMutex);
        MelonDSAndroid::flushLuaStorage();
        MelonDSAndroid::finishRewindScreenshot();
        MelonDSAndroid::writePendingGameSave();
        MelonDSAndroid::savePipelineCache();
        // Done here so the core's counters are written between frames; empty unless this is a PGO generate build.
        PgoDump::onPause();
        pthread_mutex_lock(&emuThreadMutex);
    }
    if (paused) {
        AudioDiagnostics::onEmulatorPaused();
        isThreadReallyPaused = true;
        while (paused && !stop && !isSaveUnfinished()) {
            // Wakes the callers waiting for the park: pauseAndWait() and waitForPark()
            pthread_cond_broadcast(&emuThreadCond);
            pthread_cond_wait(&emuThreadCond, &emuThreadMutex);
        }

        isRunningOn = paused;
        frameLimitError = 0;
        lastTick = getCurrentMillis();
        isThreadReallyPaused = false;
        isFirstFrameAfterPause = true;

        // The first frame after a pause starts right away, off the vsync grid, and pacing re-syncs after it
        pacing.framePacer.unlock();
        resetPacing(pacing, 0);
    }

    if (stop) {
        pthread_mutex_unlock(&emuThreadMutex);
        return false;
    }

    pthread_mutex_unlock(&emuThreadMutex);
    return true;
}

/** Gives a new helper thread of the core the emulator thread's cores and priority, or in debug builds the cores of the switch [cpusProperty]. */
static void placeHelperThread(pid_t threadId, [[maybe_unused]] const char* cpusProperty, [[maybe_unused]] const char* threadName, [[maybe_unused]] bool emulatorThreadPinned)
{
    // At a lower priority it would never run on a core where the emulator thread spins for it
    placeFrameThread(threadId);
#ifdef MELONADE_DEBUG_TOOLS
    // A new thread is pinned again, or reset to every CPU without its switch, instead of keeping the cpusemu mask.
    if (!debugPinThreadToCpus(cpusProperty, threadId, threadName) && emulatorThreadPinned)
        debugUnpinThread(threadId, threadName);
#endif
}

/** The core's threads that do part of each frame's work, by kernel thread ID, 0 while one doesn't run */
struct HelperThreads
{
    pid_t gpu2D = 0;
    pid_t gl = 0;
};

/** Reports the frame's work time to the performance hint session, with the core's 2D and OpenGL threads as helpers while they run. */
static void updatePerformanceHint(int64_t workNs, HelperThreads& sessionThreads, bool emulatorThreadPinned)
{
    if (performanceHintSession != nullptr)
    {
        // Each thread starts or stops at the start of a frame (when a setting or a Lua script changes), and its ID is known once it runs
        HelperThreads threads { MelonDSAndroid::getGpu2DThreadId(), MelonDSAndroid::getGlThreadId() };
        if (threads.gpu2D != sessionThreads.gpu2D || threads.gl != sessionThreads.gl) [[unlikely]]
        {
            if (threads.gpu2D != 0 && threads.gpu2D != sessionThreads.gpu2D)
                placeHelperThread(threads.gpu2D, "cpus2d", "GPU2DThread", emulatorThreadPinned);
            if (threads.gl != 0 && threads.gl != sessionThreads.gl)
                placeHelperThread(threads.gl, "cpusgl", "GLThread", emulatorThreadPinned);

            sessionThreads = threads;
            std::vector<pid_t> threadIds;
            for (pid_t threadId : { threads.gpu2D, threads.gl })
            {
                if (threadId != 0)
                    threadIds.push_back(threadId);
            }
            performanceHintSession->setHelperThreads(threadIds);
        }

        performanceHintSession->reportActualWorkDuration(workNs);
    }
}

/**
 * Paces the next frame to the vsync grid if possible, else by the timer; moves [lastTick] to the frame's end and returns the sleep (ms).
 * With [isPacedByHost] (LanSession) the frame starts right away, as the DS itself waits for the host, and only its vsync is planned.
 */
static double paceNextFrame(FramePacingState& pacing, int64_t workNs, u32 nLines, double linesPerFrame, int64_t startLeadNs, bool isClockHeld, bool isRunningOn, bool isPacedByHost, double& frameLimitError, double& lastTick, bool& isFpsLimited)
{
    double sleepDuration = 0;
    double currentTick = getCurrentMillis();
    double delay = currentTick - lastTick;

    // Lock the next frame's start to the display's vsync grid if possible, otherwise fall back to the timer
    isFpsLimited = limitFps.load(std::memory_order_relaxed) && !isRunningOn;
    bool isNextFramePaced = isFpsLimited && !isFastForwardEnabled.load(std::memory_order_relaxed) && isFramePacingEnabled.load(std::memory_order_relaxed)
            && schedulePacedFrame(pacing, workNs, startLeadNs, isClockHeld, isPacedByHost, currentTick, sleepDuration);

    if (isNextFramePaced)
    {
        // Start the timer limiter from scratch if pacing stops
        frameLimitError = 0;
        lastTick = currentTick;
    }
    else if (isFpsLimited && !isPacedByHost)
    {
        unlockPacingFromRunning(pacing);
        sleepDuration = runTimerLimiter(frameLimitError, nLines, linesPerFrame, delay, currentTick);
        lastTick = currentTick;
    }
    else
    {
        unlockPacingFromRunning(pacing);
        frameLimitError = 0;
        lastTick = getCurrentMillis();
    }

    return sleepDuration;
}

/** The frame's audio diagnostics, perf logger sample and overlay interval, after the pacing step. */
static void recordFrameSamples(double frameBeginTick, double lastTick, int64_t workNs, double sleepDuration, u32 nLines, bool isFpsLimited,
        bool isFirstFrameAfterPause, bool isFrameLocked, int frameDivisor, bool isAudioDiagnosticsEnabled, int audioFillAfterFrame)
{
    // The speed paced fast-forward really reaches, for the audio diagnostics
    AudioDiagnostics::onEmulatorFrameEnd(lastTick - frameBeginTick, isFpsLimited && isFastForwardEnabled.load(std::memory_order_relaxed),
            fastForwardSpeedMultiplier.load(std::memory_order_relaxed));

    AudioDiagnostics::FrameSample audioSample;
    if (isAudioDiagnosticsEnabled) [[unlikely]]
        audioSample = AudioDiagnostics::onFrame(audioFillAfterFrame, MelonDSAndroid::getAudioOutputBufferFill());

    if (PerfJNI::isFrameCaptureEnabled()) [[unlikely]]
        pushPerfSample(frameBeginTick, lastTick, workNs, sleepDuration, nLines, isFirstFrameAfterPause, isFrameLocked, frameDivisor, audioSample);
    // The frames the FPS value counts, except the first after a pause, whose interval is timed from the resume
    if (PerfJNI::isOverlayFrameCaptureEnabled() && !isFirstFrameAfterPause) [[unlikely]]
        PerfJNI::pushOverlayFrameInterval((int64_t) ((lastTick - frameBeginTick) * 1000000.0));
}

void* emulate(void*)
{
#ifdef MELONADE_DEBUG_TOOLS
    // Before the core's threads exist, so they inherit the mask (see debugPinThreadToCpus)
    bool emulatorThreadPinned = debugPinThreadToCpus("cpusemu", gettid(), "EmulatorThread");
#else
    bool emulatorThreadPinned = false;
#endif

    double startTick = getCurrentMillis();
    double lastTick = startTick;
    double lastMeasureFpsTick = startTick;
    double frameLimitError = 0.0;
    bool isFirstFrameAfterPause = true;
    bool isRunningOn = false;
    std::shared_ptr<MelonDSAndroid::LanSession> lanSession = MelonDSAndroid::getLanSession();

    FramePacingState pacing;
    upcomingFrameDueNs.store(0, std::memory_order_relaxed);

    MelonDSAndroid::start();
    double linesPerFrame = MelonDSAndroid::getLinesPerFrame();
    int64_t startLeadNs = MelonDSAndroid::getFrameStartLeadNs();

    auto manager = PerformanceHintManagerFactory::create(jniEnvHandler);
    performanceHintSession = new ThreadSafePerformanceHintSession(std::move(manager));
    // With a session the system sets the clock from each frame's work time. Without one some kernels set it from the last 20 ms of CPU load,
    // and drop it right before a frame when two sleeps fall in that time.
    bool isClockHeld = !performanceHintSession->createSession(gettid(), getTargetFrameDurationNs()) && hasTimerEvents();
#ifdef MELONADE_DEBUG_TOOLS
    isClockHeld = isClockHeld && DebugProperties::readBool("clockhold") != 0;
#endif
#ifdef MELONADE_DEBUG_TOOLS
    // The compute renderer's capture readback stats, logged as a CAPWAIT line every 300 frames that had any
    MelonDSAndroid::CaptureStats captureStatsSum;
    int captureStatsFrames = 0;
#endif
    HelperThreads sessionThreads;

    for (;;)
    {
        if (!parkWhilePaused(pacing, frameLimitError, lastTick, isFirstFrameAfterPause, isRunningOn))
            break;

        double frameBeginTick = lastTick;
        int64_t frameDueNs = pacing.nextFrameDueNs;
        int frameDivisor = pacing.nextFrameDivisor;
        bool isFrameLocked = pacing.isNextFrameLocked;
        auto frameStart = std::chrono::steady_clock::now();

        u32 nLines = MelonDSAndroid::loop(frameDueNs);

        int64_t workNs = std::chrono::nanoseconds(std::chrono::steady_clock::now() - frameStart).count();
        // The audio buffer's high point, before the frame's sleep drains it
        bool isAudioDiagnosticsEnabled = AudioDiagnostics::isEnabled();
        int audioFillAfterFrame = isAudioDiagnosticsEnabled ? MelonDSAndroid::getAudioOutputBufferFill() : 0;
        // The pacer below gets workNs, as a frame whose OpenGL work runs into the next frame doesn't slow the game down
        int64_t frameWorkNs = MelonDSAndroid::getFrameWorkNs(workNs);
        // In a multiplayer session a frame also has to hold the way to the other players and back, so the device's own work gets half of it
        int64_t hintWorkNs = lanSession && lanSession->isLinked() ? frameWorkNs * 2 : frameWorkNs;
        updatePerformanceHint(hintWorkNs, sessionThreads, emulatorThreadPinned);

#ifdef MELONADE_DEBUG_TOOLS
        logCaptureStats(captureStatsSum, captureStatsFrames);
#endif

        // Adaptive 3D's auto mode and dynamic resolution only follow frames paced at normal speed
        bool isSteadyFrame = limitFps.load(std::memory_order_relaxed) && !isFastForwardEnabled.load(std::memory_order_relaxed) && !isFirstFrameAfterPause && !isRunningOn;
        MelonDSAndroid::updateAdaptive3D(frameWorkNs, getTargetFrameDurationNs(), isSteadyFrame);
        MelonDSAndroid::updateDynamicRes(frameWorkNs, getTargetFrameDurationNs(), isSteadyFrame);

        bool isFpsLimited = false;
        bool isPacedByHost = lanSession && lanSession->isPacedByHost();
        double sleepDuration = paceNextFrame(pacing, isPacedByHost ? workNs - lanSession->getFrameWaitTime().count() : workNs, nLines, linesPerFrame, startLeadNs, isClockHeld, isRunningOn, isPacedByHost, frameLimitError, lastTick, isFpsLimited);

        recordFrameSamples(frameBeginTick, lastTick, workNs, sleepDuration, nLines, isFpsLimited, isFirstFrameAfterPause, isFrameLocked, frameDivisor,
                isAudioDiagnosticsEnabled, audioFillAfterFrame);
        isFirstFrameAfterPause = false;

        if (DebugLog::isEnabled()) [[unlikely]]
            MelonDSAndroid::logDebugFrameState(isFastForwardEnabled.load(std::memory_order_relaxed), fps, workNs);

        observedFrames++;
        if (observedFrames >= 30) {
            fps = (observedFrames * 1000.0) / (lastTick - lastMeasureFpsTick);
            lastMeasureFpsTick = lastTick;
            observedFrames = 0;
        }
    }

    if (performanceHintSession != nullptr) {
        performanceHintSession->destroySession();

        delete performanceHintSession;
        performanceHintSession = nullptr;
    }

    MelonDSAndroid::stop();
    pthread_exit(NULL);
}
