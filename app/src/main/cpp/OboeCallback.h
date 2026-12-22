#ifndef MELONDS_OBOECALLBACK_H
#define MELONDS_OBOECALLBACK_H

#include <oboe/Oboe.h>
#include "AudioDriftController.h"
#include "EmulatorCore.h"
#include "debug/AudioDiagnostics.h"

/** Grows the AAudio buffer by one burst per new xrun, up to a limit; output callback only, except [enable]. */
class AudioBufferTuner {
public:
    void enable(int32_t burstFrames, int32_t maxBufferFrames, int32_t xruns, int32_t sampleRate);
    inline bool isActive() const { return active; }
    void onCallback(oboe::AudioStream& stream, int32_t numFrames);

private:
    bool active = false;
    int32_t burstFrames = 0;
    int32_t maxBufferFrames = 0;
    int32_t lastXRuns = 0;
    // The xrun count is polled about every 100 ms
    int32_t pollIntervalFrames = 0;
    int32_t framesUntilPoll = 0;
};

class OboeCallback : public oboe::AudioStreamCallback {
private:
    int _volume;
    void (*onErrorCallback)(oboe::AudioStream* stream);
    AudioDiagnostics::CallbackClock diagnosticsClock;
    AudioDriftController driftController;
    AudioBufferTuner bufferTuner;
    // What the drift control state belongs to; it restarts when any of them changes
    const MelonDSAndroid::EmulatorCore* driftInstance = nullptr;
    uint32_t driftRateGeneration = 0;
    // The last frame read from the ring, which a gap fades out from, and the output gain from 0 (silent) to FADE_FRAMES (full), one step per frame
    int16_t lastReadFrame[2] = {0, 0};
    int fadeGain = 0;
    bool isDriftSteering = false;
    // While unprimed the callback plays silence until the fill reaches the prime target.
    bool isPrimed = false;
    bool isRepriming = false;
    const MelonDSAndroid::EmulatorCore* primeInstance = nullptr;
    uint32_t primeStartGeneration = 0;
    // A restarted stream keeps priming until the emulator thread trimmed the ring at a frame start.
    bool isWaitingForTrimBeforeFrame = false;
    uint32_t trimBeforeFrameRequest = 0;

    // Small bursts select priming mode, large bursts plain mode, which only steers.
    bool isPrimingMode = true;
    // A callback larger than this never reprimes when it comes up short, it's just padded
    int32_t maxRepriminingCallbackFrames = MIN_REPRIMING_CALLBACK_LIMIT_FRAMES;

public:
    // Priming thresholds: prime at 960, reprime at 480, trim to 960 above 1200 when repriming ends.
    static constexpr int PRIME_FRAMES = 960;
    static constexpr int REPRIME_FRAMES = 480;
    static constexpr int TRIM_THRESHOLD_FRAMES = 1200;
    static constexpr int TRIM_KEEP_FRAMES = 960;
    // Trim target at frame start: the low point, sitting under the filtered fill so the drift control starts near target.
    static constexpr int TRIM_BEFORE_FRAME_KEEP_FRAMES = 840;
    // Streams with bursts up to this many frames use priming mode
    static constexpr int32_t MAX_PRIMING_BURST_FRAMES = 256;
    // Callbacks up to max(4 bursts, this) may reprime
    static constexpr int32_t MIN_REPRIMING_CALLBACK_LIMIT_FRAMES = 480;
    // Below this part of the target the fill counts as starving (the desktop's ring counts a quarter)
    static constexpr double STARVING_FILL_FRACTION = 0.5;
    // The SPU ring holds one frame less than its 2048
    static constexpr int RING_USABLE_FRAMES = AudioDiagnostics::SPU_OUTPUT_BUFFER_FRAMES - 1;

    // Gaps in the output fade out from the last frame and back in over this many frames (1.5 ms at 48 kHz)
    static constexpr int FADE_FRAMES = 72;

    static bool isPrimingModeBurst(int32_t burstFrames) { return burstFrames > 0 && burstFrames <= MAX_PRIMING_BURST_FRAMES; }

    std::weak_ptr<MelonDSAndroid::EmulatorCore> activeInstance;

    OboeCallback(int volume, void (*onErrorCallback)(oboe::AudioStream* stream));
    /** Turns on buffer growth for a low latency stream; call before the stream starts. */
    void enableBufferTuning(int32_t burstFrames, int32_t maxBufferFrames, int32_t xruns, int32_t sampleRate);
    /** Picks priming or plain mode from the burst size; call before the stream starts. */
    void setBurstFrames(int32_t burstFrames);
    oboe::DataCallbackResult onAudioReady(oboe::AudioStream *stream, void *audioData, int32_t numFrames) override;
    void onErrorAfterClose(oboe::AudioStream* stream, oboe::Result result) override;

private:
    // Fades the [numRead] frames read in after silence, and fills the rest up to [numFrames] with a fade from the last frame read to silence
    void applyFades(int16_t* samples, int numRead, int numFrames);
    // [canSteer] is false while the callback is priming: the skew then stays at its base and the drift control restarts once it's primed
    void updateOutputSkew(MelonDSAndroid::EmulatorCore& instance, int32_t numFrames, int32_t sampleRate, bool canSteer, bool isDiagnosticsEnabled);
};


#endif //MELONDS_OBOECALLBACK_H
