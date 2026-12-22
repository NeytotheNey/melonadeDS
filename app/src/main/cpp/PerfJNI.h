#ifndef PERFJNI_H
#define PERFJNI_H

#include <cstddef>
#include <cstdint>

// One sample per frame; field order and flags must match MelonEmulator.PERF_FRAME_*.
static constexpr std::size_t PERF_FRAME_SAMPLE_FIELDS = 10;

/** The perf logger's and the performance overlay's sample rings: the emulator thread pushes, the JNI calls in PerfJNI.cpp drain. */
namespace PerfJNI
{
    /** Whether the perf logger captures, so the emulator thread pushes one sample per frame. */
    bool isFrameCaptureEnabled();
    void pushFrameSample(const int64_t (&sample)[PERF_FRAME_SAMPLE_FIELDS]);
    /** Whether the overlay's 1% low wants the frame intervals. */
    bool isOverlayFrameCaptureEnabled();
    void pushOverlayFrameInterval(int64_t intervalNs);
}

#endif //PERFJNI_H
