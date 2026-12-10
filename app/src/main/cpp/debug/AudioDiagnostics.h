#ifndef AUDIODIAGNOSTICS_H
#define AUDIODIAGNOSTICS_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <oboe/Oboe.h>
#include "Configuration.h"
#include "MonotonicClock.h"

/** Opt-in audio diagnostics: off costs one check in the output callback, on uses only relaxed atomics. */
namespace AudioDiagnostics
{

constexpr int SPU_OUTPUT_SAMPLE_RATE = 48000;
constexpr int SPU_OUTPUT_BUFFER_FRAMES = 2048;

// Layout of getTotals(); must match MelonEmulator.AUDIO_TOTAL_* (the count is checked at startup)
enum Total
{
    TOTAL_CALLBACKS = 0,
    TOTAL_CALLBACK_FRAMES,
    TOTAL_UNDERRUN_CALLBACKS,
    TOTAL_SILENCE_FRAMES,
    // Since the last performance capture started
    TOTAL_MAX_CALLBACK_GAP_NS,
    TOTAL_MAX_CALLBACK_FRAMES,
    // -1 if no stream so far could report them
    TOTAL_XRUNS,
    TOTAL_STREAM_OPENS,
    TOTAL_STREAM_ERRORS,
    // The part of TOTAL_UNDERRUN_CALLBACKS and TOTAL_SILENCE_FRAMES that happened while fast-forwarding
    TOTAL_FAST_FORWARD_UNDERRUN_CALLBACKS,
    TOTAL_FAST_FORWARD_SILENCE_FRAMES,
    // The output stream's AAudio buffer size in frames: the last stream's if none is open, -1 if there never was one.
    TOTAL_BUFFER_SIZE,
    TOTAL_BUFFER_SIZE_AT_OPEN,
    // How many times a stream's buffer grew after an xrun
    TOTAL_BUFFER_GROWS,
    // Frames of silence played while priming, which aren't underruns.
    TOTAL_PRIME_WAIT_FRAMES,
    // How many times the ring ran dry, so the callback primed again
    TOTAL_REPRIMES,
    // How many times the callback trimmed the ring when priming ended, and the frames it dropped
    TOTAL_PRIME_TRIMS,
    TOTAL_PRIME_TRIM_FRAMES,
    // Totals since the audio session was set up (onAudioSessionStart()).
    TOTAL_SESSION_PRIME_WAIT_FRAMES,
    TOTAL_SESSION_REPRIMES,
    TOTAL_SESSION_PRIME_TRIMS,
    TOTAL_SESSION_PRIME_TRIM_FRAMES,
    TOTAL_COUNT,
};

extern std::atomic_bool enabled;

inline bool isEnabled()
{
    return enabled.load(std::memory_order_relaxed);
}

void setDebugLogEnabled(bool isEnabled);
/** Also resets the maxima from getTotals() when [isEnabled] is true. */
void setPerfCaptureEnabled(bool isEnabled);

struct CallbackCounters
{
    std::atomic<int64_t> callbacks { 0 };
    std::atomic<int64_t> frames { 0 };
    std::atomic<int64_t> underruns { 0 };
    std::atomic<int64_t> silenceFrames { 0 };
    std::atomic<int64_t> fastForwardUnderruns { 0 };
    std::atomic<int64_t> fastForwardSilenceFrames { 0 };
    // The priming counters below are counted even while the diagnostics are off: they only change while priming, which is rare
    std::atomic<int64_t> primeWaitFrames { 0 };
    std::atomic<int64_t> reprimes { 0 };
    std::atomic<int64_t> primeTrims { 0 };
    std::atomic<int64_t> primeTrimFrames { 0 };
    // Taken by the debug log every second
    std::atomic<int64_t> windowMaxGapNs { 0 };
    std::atomic<int64_t> windowMaxFrames { 0 };
    // Reset when a performance capture starts
    std::atomic<int64_t> sessionMaxGapNs { 0 };
    std::atomic<int64_t> sessionMaxFrames { 0 };
};

extern CallbackCounters counters;

/** The output callback's drift control as of its last callback, updated only while [isEnabled]. */
struct DriftState
{
    // How far the skew is from its base, in parts per million
    std::atomic<int32_t> skewPpm { 0 };
    // The low-pass filtered ring fill the control steers by, in frames, or -1 while it isn't steering (muted or unlimited fast-forward)
    std::atomic<int32_t> filteredFill { -1 };
};

extern DriftState driftState;
// Bumped whenever the time since the last callback stops meaning anything (stream started or paused, diagnostics turned on)
extern std::atomic<uint32_t> callbackClockGeneration;

/** Owned by one output callback object and touched only by its callback. */
struct CallbackClock
{
    int64_t lastCallbackNs = 0;
    uint32_t generation = 0;
};

inline void storeMax(std::atomic<int64_t>& target, int64_t value)
{
    int64_t current = target.load(std::memory_order_relaxed);
    while (value > current && !target.compare_exchange_weak(current, value, std::memory_order_relaxed)) {}
}

/** Output callback, on entry; call only while [isEnabled]. */
inline void onCallback(CallbackClock& clock, int32_t numFrames)
{
    int64_t nowNs = monotonicNanos();

    counters.callbacks.fetch_add(1, std::memory_order_relaxed);
    counters.frames.fetch_add(numFrames, std::memory_order_relaxed);
    storeMax(counters.windowMaxFrames, numFrames);
    storeMax(counters.sessionMaxFrames, numFrames);

    uint32_t generation = callbackClockGeneration.load(std::memory_order_relaxed);
    if (generation == clock.generation && clock.lastCallbackNs != 0)
    {
        int64_t gapNs = nowNs - clock.lastCallbackNs;
        storeMax(counters.windowMaxGapNs, gapNs);
        storeMax(counters.sessionMaxGapNs, gapNs);
    }
    clock.generation = generation;
    clock.lastCallbackNs = nowNs;
}

/** Output callback: the ring had fewer than [numFrames] ready, so [missingFrames] were filled; only while [isEnabled]. */
inline void onUnderrun(int32_t missingFrames, bool isFastForward)
{
    counters.underruns.fetch_add(1, std::memory_order_relaxed);
    counters.silenceFrames.fetch_add(missingFrames, std::memory_order_relaxed);
    if (isFastForward)
    {
        counters.fastForwardUnderruns.fetch_add(1, std::memory_order_relaxed);
        counters.fastForwardSilenceFrames.fetch_add(missingFrames, std::memory_order_relaxed);
    }
}

/** Output callback, after it set the skew ([adjustment] is its relative distance from base); only while [isEnabled]. */
inline void onDriftUpdate(double adjustment, int filteredFill)
{
    driftState.skewPpm.store((int32_t) (adjustment * 1000000.0), std::memory_order_relaxed);
    driftState.filteredFill.store(filteredFill, std::memory_order_relaxed);
}

/** Output callback, lock-free: records a buffer growth from [oldSize] to [newSize] at [xruns], logged later. */
void onBufferSizeChanged(int32_t oldSize, int32_t newSize, int32_t xruns);

/** Output callback: played [numFrames] of silence while priming; counted even when diagnostics are off. */
inline void onPrimeWait(int32_t numFrames)
{
    counters.primeWaitFrames.fetch_add(numFrames, std::memory_order_relaxed);
}

/** Output callback: the ring ran dry so it primes again; counted even when diagnostics are off. */
inline void onReprime()
{
    counters.reprimes.fetch_add(1, std::memory_order_relaxed);
}

/** Output callback: priming ended over target and dropped [droppedFrames]; counted even when diagnostics are off. */
inline void onPrimeTrim(int droppedFrames)
{
    counters.primeTrims.fetch_add(1, std::memory_order_relaxed);
    counters.primeTrimFrames.fetch_add(droppedFrames, std::memory_order_relaxed);
}

/** A new emulation session set up its audio, which starts the TOTAL_SESSION_* counts. */
void onAudioSessionStart();

// Stream lifecycle, called with audioOutputMutex held (MelonDSAudio.cpp) except onStreamError, which runs on Oboe's error thread

/** [bufferSizeLimit] is the largest buffer size, [isBufferTuned] whether it grows on xruns. */
void onStreamOpened(oboe::AudioStream& stream, MelonDSAndroid::AudioLatency requestedLatency, const char* reason, int32_t bufferSizeLimit, bool isBufferTuned);
void onStreamOpenFailed(oboe::Result result, MelonDSAndroid::AudioLatency requestedLatency, const char* reason);
void onStreamClosing(oboe::AudioStream& stream);
// Before requestStart(), so callbacks still running from before a pause can't bridge the pause
void onStreamStarting();
// After requestStart() succeeded
void onStreamStarted();
void onStreamPaused();
void onStreamError(oboe::Result result);
/** Called with audioOutputMutex held, by pollAudioOutputXRuns(). */
void onXRunCount(oboe::AudioStream& stream);

/** Emulator thread, per frame while [isEnabled]: ring fill right after the frame (high) and after its sleep (low). */
struct FrameSample
{
    // -1 when the frame wasn't sampled (the diagnostics were off when it ran)
    int64_t fill = -1;
    // Frames the callback filled with silence or repeats since the previous frame
    int64_t silenceFrames = 0;
    // The ring was full after the frame, so emulator samples were dropped
    bool isBufferFull = false;
    // The output skew's distance from its base (AudioDiagnostics::DriftState::skewPpm)
    int64_t skewPpm = 0;
    // The speed paced fast-forward really reached (getAchievedSpeed()) in thousandths, or -1 if unknown or not fast-forwarding
    int64_t achievedSpeedMilli = -1;
};

FrameSample onFrame(int fillAfterFrame, int fillBeforeNextFrame);

/** Emulator thread, after each frame's sleep: measures the real paced fast-forward speed from [intervalMs]. */
void onEmulatorFrameEnd(double intervalMs, bool isPacedFastForward, float requestedSpeed);
// Emulator thread, when it parks for a pause, which starts the achieved speed over
void onEmulatorPaused();
/** Lock-free: the real paced fast-forward speed, smoothed, or 0 if not yet known. */
float getAchievedSpeed();

/** Emulator thread, from the heartbeat: logs this second's audio line and buffer size changes. */
void logSecond(uint32_t frame);

/** Emulator thread or parked: restarts the per-second stats and logs the current stream's facts. */
void resetForDebugLog();
// resetForDebugLog() runs on recording start and game start, so the stream's facts log only if not yet logged.

/** Fills [totals] (TOTAL_COUNT entries), cumulative since process start apart from the maxima. */
void getTotals(int64_t* totals);

/** The current stream's facts as space-separated key=value pairs, or empty if no stream is open. */
std::size_t getStreamInfo(char* buffer, std::size_t size);

constexpr std::size_t MAX_STREAM_INFO_LENGTH = 320;
constexpr std::size_t MAX_PENDING_EVENTS = 32;

struct StreamEvent
{
    // CLOCK_MONOTONIC
    int64_t timestampNs;
    char name[32];
    char detail[MAX_STREAM_INFO_LENGTH];
};

/** Copies up to [maxEvents] stream events recorded during a perf capture, oldest first; returns the count. */
std::size_t takeEvents(StreamEvent* events, std::size_t maxEvents);

}

#endif //AUDIODIAGNOSTICS_H
