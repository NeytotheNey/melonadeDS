#include <jni.h>
#include <algorithm>
#include <atomic>
#include "PerfJNI.h"
#include "perf/FrameSampleRing.h"
#include "perf/GpuMemoryTracker.h"
#include "debug/AudioDiagnostics.h"

static FrameSampleRing<16384, PERF_FRAME_SAMPLE_FIELDS> perfFrameSamples;
static std::atomic_bool isPerfCaptureEnabled = false;
// Frame intervals (ns) for the performance overlay's 1% low; pushed by the emulator thread, drained by the overlay's sampler thread
static FrameSampleRing<2048, 1> overlayFrameIntervals;
// The sampler that turned the overlay's capture on, or 0 while it's off; an older sampler's late stop then can't turn off a newer one's
static std::atomic<int64_t> overlayFrameCaptureOwner = 0;

namespace PerfJNI
{

bool isFrameCaptureEnabled()
{
    return isPerfCaptureEnabled.load(std::memory_order_relaxed);
}

void pushFrameSample(const int64_t (&sample)[PERF_FRAME_SAMPLE_FIELDS])
{
    perfFrameSamples.push(sample);
}

bool isOverlayFrameCaptureEnabled()
{
    return overlayFrameCaptureOwner.load(std::memory_order_relaxed) != 0;
}

void pushOverlayFrameInterval(int64_t intervalNs)
{
    const int64_t interval[1] = { intervalNs };
    overlayFrameIntervals.push(interval);
}

}

extern "C"
{
JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setPerformanceCaptureEnabled(JNIEnv* env, jobject thiz, jboolean enabled)
{
    if (enabled)
    {
        // Drop samples left over from a previous capture, from the same thread that drains them
        perfFrameSamples.discardAll();
    }
    AudioDiagnostics::setPerfCaptureEnabled(enabled);
    isPerfCaptureEnabled = enabled;
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_drainPerformanceFrameSamples(JNIEnv* env, jobject thiz, jlongArray buffer)
{
    const std::size_t fields = decltype(perfFrameSamples)::FIELDS;
    std::size_t maxSamples = (std::size_t) env->GetArrayLength(buffer) / fields;

    std::size_t count = perfFrameSamples.drain(maxSamples, [&](const int64_t* source, std::size_t sampleOffset, std::size_t sampleCount) {
        env->SetLongArrayRegion(buffer, (jsize) (sampleOffset * fields), (jsize) (sampleCount * fields), (const jlong*) source);
    });
    return (jint) count;
}

JNIEXPORT jlong JNICALL
Java_me_magnum_melonds_MelonEmulator_getDroppedPerformanceFrameSampleCount(JNIEnv* env, jobject thiz)
{
    return (jlong) perfFrameSamples.getDroppedSampleCount();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_setOverlayFrameCaptureEnabled(JNIEnv* env, jobject thiz, jboolean enabled, jlong owner)
{
    if (enabled)
    {
        // Intervals left over from before are stale, and this is the thread that drains them
        overlayFrameIntervals.discardAll();
        overlayFrameCaptureOwner = owner;
        return;
    }
    int64_t expectedOwner = owner;
    overlayFrameCaptureOwner.compare_exchange_strong(expectedOwner, 0);
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_drainOverlayFrameIntervals(JNIEnv* env, jobject thiz, jlongArray buffer)
{
    std::size_t count = overlayFrameIntervals.drain((std::size_t) env->GetArrayLength(buffer), [&](const int64_t* source, std::size_t offset, std::size_t sampleCount) {
        env->SetLongArrayRegion(buffer, (jsize) offset, (jsize) sampleCount, (const jlong*) source);
    });
    // A full buffer may have left some behind; they're dropped, so the next drain starts from the newest frames
    if (count == (std::size_t) env->GetArrayLength(buffer))
        overlayFrameIntervals.discardAll();
    return (jint) count;
}

JNIEXPORT jlong JNICALL
Java_me_magnum_melonds_MelonEmulator_getGpuMemoryBytes(JNIEnv* env, jobject thiz)
{
    return (jlong) GpuMemoryTracker::getTotalBytes();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_addKotlinGpuMemoryBytes(JNIEnv* env, jobject thiz, jlong deltaBytes)
{
    GpuMemoryTracker::addKotlinBytes(deltaBytes);
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_getPerformanceFrameSampleFieldCount(JNIEnv* env, jobject thiz)
{
    return (jint) PERF_FRAME_SAMPLE_FIELDS;
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_getAudioDiagnosticsTotalCount(JNIEnv* env, jobject thiz)
{
    return (jint) AudioDiagnostics::TOTAL_COUNT;
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_MelonEmulator_getAudioDiagnosticsTotals(JNIEnv* env, jobject thiz, jlongArray totals)
{
    int64_t values[AudioDiagnostics::TOTAL_COUNT];
    AudioDiagnostics::getTotals(values);
    jsize count = std::min(env->GetArrayLength(totals), (jsize) AudioDiagnostics::TOTAL_COUNT);
    env->SetLongArrayRegion(totals, 0, count, (const jlong*) values);
}

JNIEXPORT jstring JNICALL
Java_me_magnum_melonds_MelonEmulator_getAudioStreamInfo(JNIEnv* env, jobject thiz)
{
    char info[AudioDiagnostics::MAX_STREAM_INFO_LENGTH];
    if (AudioDiagnostics::getStreamInfo(info, sizeof(info)) == 0)
        return nullptr;
    return env->NewStringUTF(info);
}

JNIEXPORT jint JNICALL
Java_me_magnum_melonds_MelonEmulator_drainAudioStreamEvents(JNIEnv* env, jobject thiz, jlongArray timestamps, jobjectArray names, jobjectArray details)
{
    AudioDiagnostics::StreamEvent events[AudioDiagnostics::MAX_PENDING_EVENTS];
    std::size_t maxEvents = std::min({ (std::size_t) env->GetArrayLength(timestamps), (std::size_t) env->GetArrayLength(names), (std::size_t) env->GetArrayLength(details), AudioDiagnostics::MAX_PENDING_EVENTS });
    std::size_t count = AudioDiagnostics::takeEvents(events, maxEvents);
    for (std::size_t i = 0; i < count; i++)
    {
        jlong timestamp = events[i].timestampNs;
        env->SetLongArrayRegion(timestamps, (jsize) i, 1, &timestamp);
        jstring name = env->NewStringUTF(events[i].name);
        jstring detail = env->NewStringUTF(events[i].detail);
        env->SetObjectArrayElement(names, (jsize) i, name);
        env->SetObjectArrayElement(details, (jsize) i, detail);
        env->DeleteLocalRef(name);
        env->DeleteLocalRef(detail);
    }
    return (jint) count;
}
}
