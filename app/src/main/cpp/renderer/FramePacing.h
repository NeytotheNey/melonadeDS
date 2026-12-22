#ifndef FRAMEPACING_H
#define FRAMEPACING_H

#include <atomic>
#include <cstdint>

/** Tracks vsync timestamps and estimates the refresh period (CLOCK_MONOTONIC ns); the UI thread writes, others read. */
class DisplayVsyncTracker
{
public:
    /** Writer side: always the same thread; never allocates or blocks. */
    void onVsync(int64_t vsyncTimeNs);

    /** Timestamp of the latest vsync, or 0 if none seen. */
    int64_t getLastVsyncNs() const
    {
        return lastVsyncNs.load(std::memory_order_acquire);
    }

    /** Estimated refresh period, or 0 if not known yet. */
    int64_t getRefreshPeriodNs() const
    {
        return refreshPeriodNs.load(std::memory_order_relaxed);
    }

private:
    // Intervals outside of this range (over 250Hz, or under 20Hz, as when the app goes to the background) are never used
    static constexpr double MIN_INTERVAL_NS = 4000000.0;
    static constexpr double MAX_INTERVAL_NS = 50000000.0;
    // Intervals within this fraction of the current estimate are averaged into it
    static constexpr double MATCHING_INTERVAL_TOLERANCE = 0.1;
    static constexpr double SMOOTHING_FACTOR = 1.0 / 16.0;
    // Consecutive off-estimate intervals before replacing it, so it follows rate changes but not missed callbacks.
    static constexpr int RESEED_SHORTER_INTERVAL_COUNT = 3;
    static constexpr int RESEED_LONGER_INTERVAL_COUNT = 4;

    void trackInterval(double interval);
    void publishPeriod();

    std::atomic<int64_t> lastVsyncNs{0};
    std::atomic<int64_t> refreshPeriodNs{0};

    // Only accessed by the writer
    int64_t lastWriterVsyncNs = 0;
    double smoothedPeriodNs = 0.0;
    double candidatePeriodNs = 0.0;
    int candidateIntervalCount = 0;
};

/** Schedules frame starts on the vsync grid from the emulator thread only; falls back to immediate starts when overloaded. */
class VsyncFramePacer
{
public:
    static constexpr int MAX_REFRESH_DIVISOR = 4;
    // Frames start this long after a vsync
    static constexpr int64_t VSYNC_OFFSET_NS = 500000;
    // Pacing is only used while vsyncs keep arriving
    static constexpr int64_t MAX_VSYNC_AGE_NS = 100000000;
    // Keep the frame chain if the period is within this fraction of the previous one, true for any two paced rates.
    static constexpr double MATCHING_FRAME_PERIOD_TOLERANCE = 0.02;
    // Frames are only locked to the display if refresh_hz / 60 is within this fraction of a whole number
    static constexpr double REFRESH_RATIO_TOLERANCE = 0.005;
    // Being late by up to this fraction of a refresh (1/4, wake-up latency) is ignored
    static constexpr int64_t LATE_SLACK_REFRESH_DENOMINATOR = 4;
    // A target up to 1/8 refresh past a grid point still goes to that point, not the next one.
    static constexpr int64_t CARRY_OVER_TOLERANCE_REFRESH_DENOMINATOR = 8;
    // The emulator is considered overloaded after this many frames in a row over budget
    static constexpr int OVERLOADED_AFTER_FRAMES = 2;
    // Each frame, the phase correction moves the target this fraction (1/8) of the way back to the closest grid point...
    static constexpr int64_t PHASE_CORRECTION_GAIN_DENOMINATOR = 8;
    // ...but never by more than this percentage of a frame period, so that the emulation speed never changes by more than that
    static constexpr int64_t MAX_PHASE_CORRECTION_PERCENT = 2;

    /** Refreshes per 60 FPS frame (1 to [MAX_REFRESH_DIVISOR]) if the display is within 0.5% of a multiple of 60Hz, else 0. */
    static int getRefreshDivisor(int64_t nowNs, int64_t lastVsyncNs, int64_t refreshPeriodNs);

    struct FrameSchedule
    {
        // When the frame should start, right away if that isn't after the current time
        int64_t startNs;
        // Vsync the frame is due on, or 0 to present it as soon as it's ready
        int64_t dueNs;
        // Whether the frame's start is locked to the vsync grid
        bool isLocked;
    };

    /** Forgets the phase and previous due time when the next frame is unpaced, so it re-syncs to the grid. */
    void unlock()
    {
        isLocked = false;
        isOverloaded = false;
        overBudgetFrames = 0;
        lastDueNs = 0;
    }

    /** Like [unlock] for pacing stopping mid-run: the due time for the first unpaced frame, or 0 if the last was unpaced. */
    int64_t unlockFromRunning()
    {
        int64_t handoffDueNs = lastDueNs != 0 ? lastDueNs + lastFramePeriodNs : 0;
        unlock();
        return handoffDueNs;
    }

    /** Schedules the next frame; [lastWorkNs] is how long the last frame took to emulate. */
    FrameSchedule scheduleNextFrame(int64_t nowNs, int64_t lastVsyncNs, int64_t refreshPeriodNs, int divisor, int64_t lastWorkNs, bool isBufferEnabled);

private:
    static int64_t floorMod(int64_t value, int64_t divisor)
    {
        int64_t result = value % divisor;
        return result < 0 ? result + divisor : result;
    }

    /** Moves the target toward the closest grid point, clamped so speed never changes by more than 2%. */
    static int64_t getPhaseCorrection(int64_t targetNs, int64_t gridOriginNs, int64_t refreshPeriodNs, int64_t framePeriodNs);

    /** First grid point at or after [nowNs], always under one refresh period away. */
    static int64_t getNextGridPoint(int64_t nowNs, int64_t gridOriginNs, int64_t refreshPeriodNs);

    FrameSchedule scheduleLockedFrame(int64_t targetNs, int64_t dueOffsetNs, int64_t refreshPeriodNs, int64_t framePeriodNs);
    FrameSchedule scheduleOverloadedFrame(int64_t nowNs, int64_t gridOriginNs, int64_t refreshPeriodNs, int64_t framePeriodNs);

    bool isLocked = false;
    bool isOverloaded = false;
    int lockedDivisor = 0;
    int overBudgetFrames = 0;
    int64_t lastTargetNs = 0;
    // Due time (0 if it wasn't paced) and frame period of the last scheduled frame
    int64_t lastDueNs = 0;
    int64_t lastFramePeriodNs = 0;
};

/** The emulator thread's pacing of the next frame, carried from one frame to the next; the caller publishes the due time. */
struct FramePacingState
{
    VsyncFramePacer framePacer;
    // Presentation due time (0 when the next frame isn't paced) and refresh divisor of the next frame
    int64_t nextFrameDueNs = 0;
    int nextFrameDivisor = 0;
    // Whether the next frame's start is locked to the vsync grid (overloaded frames have a due time but aren't locked)
    bool isNextFrameLocked = false;

    /** The next frame is unpaced: it starts now and is due at [dueNs] (0 means as soon as ready). */
    void reset(int64_t dueNs)
    {
        nextFrameDueNs = dueNs;
        isNextFrameLocked = false;
        nextFrameDivisor = 0;
    }

    /** Locks the next frame's start to the vsync grid and sets [startNs] to the time to sleep until; false when frames cannot be locked. */
    bool schedulePacedFrame(int64_t nowNs, int64_t lastVsyncNs, int64_t refreshPeriodNs, int64_t workNs, bool isBufferEnabled, int64_t& startNs);
};

/** The timer limiter of unpaced frames: adds the frame's time step less its [delayMs] to [frameLimitError], clamped to one step; all in ms. */
void addFrameLimitStep(double& frameLimitError, double frameTimeStepMs, double delayMs);

#endif //FRAMEPACING_H
