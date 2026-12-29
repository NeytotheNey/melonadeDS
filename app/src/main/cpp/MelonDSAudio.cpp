#include "MelonDSAudio.h"
#include "MicInputOboeCallback.h"
#include "debug/AudioDiagnostics.h"
#include "mic_blow.h"
#include "OboeCallback.h"
#include "Platform.h"
#include <oboe/Oboe.h>
#include <algorithm>
#include <atomic>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

#define MIC_BUFFER_SIZE 2048

// The largest output buffer used (it's also capped by the stream's capacity)
static constexpr int32_t MAX_OUTPUT_BUFFER_FRAMES = 2048;
// Where a low latency output buffer starts, in bursts: a bit over the worst callback gap measured on the Fold (4.7 ms, with 2 ms bursts)
static constexpr int32_t INITIAL_LOW_LATENCY_BUFFER_BURSTS = 3;

// Written with both audioOutputMutex and audioFastForwardMutex held, so either one is enough to read it
static std::weak_ptr<MelonDSAndroid::EmulatorCore> activeInstance;

// Guards the stream state shared by the audio control thread, setup, cleanup and Oboe's error thread; never taken in the data callback.
static std::mutex audioOutputMutex;
// Guards the fast-forward state and its ring trims, so a fast-forward toggle never waits for a stream call; never taken in the data callback.
static std::mutex audioFastForwardMutex;
static std::shared_ptr<oboe::AudioStream> audioStream;
static std::shared_ptr<OboeCallback> outputCallback;
// Whether the app wants audio playing, so a stream reset after a device disconnect doesn't start playback while the emulator is paused
static bool isAudioRunning = false;

// A start can block for seconds in a stuck audio server, so callers only post the wanted state to the audio control thread.
static std::mutex audioControlMutex;
static std::condition_variable audioControlCondition;
// Written by callers and read by the audio control thread, both under audioControlMutex
static bool isAudioRunRequested = false;
static bool isAudioRunPending = false;
static uint32_t requestedAudioSessionGeneration = 0;
static bool isMicUpdatePending = false;
static bool isAudioSettingsPending = false;
static MelonDSAndroid::AudioSettings requestedAudioSettings;
static uint32_t requestedAudioSettingsGeneration = 0;
// Changed by setupAudio() and cleanupAudio() under audioOutputMutex, read lock-free by callers: a request from an ended session is never applied
static std::atomic<uint32_t> audioSessionGeneration = 0;

// Only used with audioOutputMutex held, so the audio control thread, setup and cleanup never race on it
static std::shared_ptr<oboe::AudioStream> micInputStream;
// Changed and read with micBufferMutex held, as the emulator thread reads the mic from it
static std::shared_ptr<MicInputOboeCallback> micInputCallback;

static MelonDSAndroid::AudioSettings currentAudioSettings;
// Read lock-free by the output data callback to decide whether to output silence while fast-forwarding
static std::atomic_bool isAudioFastForwardActive = false;
static std::atomic_bool muteFastForwardAudio = false;
static std::atomic<float> audioFastForwardSpeed = 0;
static std::atomic<uint32_t> audioRateGeneration = 0;
static std::atomic<uint32_t> audioStartGeneration = 0;
// Whether the current output stream trims the ring (priming mode, small bursts: OboeCallback::isPrimingModeBurst())
static std::atomic_bool areAudioOutputTrimsEnabled = true;
// Set when fast-forward ends so the emulator thread trims once more after its last frame.
static constexpr int32_t POST_FRAME_TRIM_EXTRA_FRAMES = 400;
static std::atomic_bool isAudioTrimAfterFramePending = false;
// Trim request counter: the callback bumps it, the emulator thread stores the value it answered.
static std::atomic<uint32_t> audioTrimBeforeFrameRequest = 0;
static std::atomic<uint32_t> audioTrimBeforeFrameDone = 0;
static std::mutex micBufferMutex;
static int actualMicSource = 0;
// Set by the UI thread (the player) and the emulator thread (the game), read by the emulator and audio control threads
static std::atomic_bool isMicInputEnabled = true;
static std::atomic_bool isMicOn = false;
static int micBlowReadPos = 0;

namespace MelonDSAndroid
{
    // AUDIO OUTPUT

    void resetAudioOutputStream(oboe::AudioStream* erroredStream);

    // Call with audioFastForwardMutex held; it takes the SPU audio lock inside, so never take the mutex while holding that.
    static int trimOutput(EmulatorCore& instance)
    {
        if (!areAudioOutputTrimsEnabled.load(std::memory_order_relaxed))
            return 0;
        return instance.trimAudioOutput(OboeCallback::TRIM_THRESHOLD_FRAMES, OboeCallback::TRIM_KEEP_FRAMES);
    }

    static void trimActiveOutput()
    {
        if (std::shared_ptr<EmulatorCore> instance = activeInstance.lock())
            trimOutput(*instance);
    }

    // Called before every requestStart() of the output stream, with audioOutputMutex held
    static void onOutputStreamStarting()
    {
        AudioDiagnostics::onStreamStarting();
        if (audioStream && audioStream->getState() != oboe::StreamState::Started && audioStream->getState() != oboe::StreamState::Starting)
            audioStartGeneration++;
    }

    // Call these with audioOutputMutex held; [reason] goes to the audio diagnostics.
    void setupAudioOutputStream(AudioLatency audioLatency, int volume, const char* reason)
    {
        oboe::PerformanceMode performanceMode;
        switch (audioLatency) {
            case AudioLatency::Low:
                performanceMode = oboe::PerformanceMode::LowLatency;
                break;
            case AudioLatency::High:
                performanceMode = oboe::PerformanceMode::PowerSaving;
                break;
            default:
                performanceMode = oboe::PerformanceMode::None;
        }

        outputCallback = std::make_shared<OboeCallback>(volume, resetAudioOutputStream);

        outputCallback->activeInstance = activeInstance;

        oboe::AudioStreamBuilder streamBuilder;
        streamBuilder.setChannelCount(2);
        streamBuilder.setSampleRate(48000);
        streamBuilder.setFormat(oboe::AudioFormat::I16);
        streamBuilder.setFormatConversionAllowed(true);
        streamBuilder.setDirection(oboe::Direction::Output);
        streamBuilder.setPerformanceMode(performanceMode);
        streamBuilder.setSharingMode(oboe::SharingMode::Shared);
        streamBuilder.setUsage(oboe::Usage::Game);
        streamBuilder.setDataCallback(outputCallback);
        streamBuilder.setErrorCallback(outputCallback);

        oboe::Result result = streamBuilder.openStream(audioStream);
        if (result != oboe::Result::OK) {
            melonDS::Platform::Log(melonDS::Platform::LogLevel::Error, "Failed to init audio stream");
            outputCallback = nullptr;
            AudioDiagnostics::onStreamOpenFailed(result, audioLatency, reason);
        } else {
            audioStream->setPerformanceHintEnabled(true);

            // A low latency stream starts with a small buffer that grows by a burst on every xrun, up to MAX_OUTPUT_BUFFER_FRAMES
            int32_t bufferSizeLimit = std::min(audioStream->getBufferCapacityInFrames(), MAX_OUTPUT_BUFFER_FRAMES);
            int32_t burstFrames = audioStream->getFramesPerBurst();
            // Small bursts prime, reprime and trim, while large ones (no low latency path, Bluetooth, say) only steer
            outputCallback->setBurstFrames(burstFrames);
            areAudioOutputTrimsEnabled = OboeCallback::isPrimingModeBurst(burstFrames);
            bool isBufferTuned = audioStream->getPerformanceMode() == oboe::PerformanceMode::LowLatency && burstFrames > 0
                    && audioStream->isXRunCountSupported();
            audioStream->setBufferSizeInFrames(isBufferTuned ? std::min(burstFrames * INITIAL_LOW_LATENCY_BUFFER_BURSTS, bufferSizeLimit) : bufferSizeLimit);
            if (isBufferTuned) {
                oboe::ResultWithValue<int32_t> xruns = audioStream->getXRunCount();
                outputCallback->enableBufferTuning(burstFrames, bufferSizeLimit, xruns ? xruns.value() : 0, audioStream->getSampleRate());
            }
            AudioDiagnostics::onStreamOpened(*audioStream, audioLatency, reason, bufferSizeLimit, isBufferTuned);
        }
    }

    void cleanupAudioOutputStream()
    {
        if (audioStream) {
            AudioDiagnostics::onStreamClosing(*audioStream);
            oboe::StreamState state = audioStream->getState();
            if (state < oboe::StreamState::Closing) {
                audioStream->requestStop();
                audioStream->close();
            } else if (state == oboe::StreamState::Disconnected) {
                // Close a Disconnected stream too, to free its handle (a second close from Oboe's thread is a no-op).
                audioStream->close();
            }

            audioStream = nullptr;
            outputCallback = nullptr;
        }
    }

    void recreateAudioOutputStream(AudioLatency audioLatency, int volume, const char* reason)
    {
        cleanupAudioOutputStream();
        setupAudioOutputStream(audioLatency, volume, reason);
    }

    // Recreates the stream if it disconnected without an error callback; call with audioOutputMutex held.
    void startAudioOutputStream(AudioLatency audioLatency, int volume)
    {
        if (audioStream && audioStream->getState() == oboe::StreamState::Disconnected) {
            recreateAudioOutputStream(audioLatency, volume, "disconnected while stopped");
        }

        if (!audioStream)
            return;

        onOutputStreamStarting();
        oboe::Result result = audioStream->requestStart();
        if (result == oboe::Result::ErrorDisconnected) {
            recreateAudioOutputStream(audioLatency, volume, "disconnected on start");
            if (!audioStream)
                return;
            onOutputStreamStarting();
            result = audioStream->requestStart();
        }

        if (result == oboe::Result::OK)
            AudioDiagnostics::onStreamStarted();
    }

    void resetAudioOutputStream(oboe::AudioStream* erroredStream)
    {
        // Runs on Oboe's error thread after Oboe closed the errored stream, so cleanupAudioOutputStream() won't close it again.
        std::lock_guard<std::mutex> lock(audioOutputMutex);

        // The stream was already replaced or cleaned up in the meantime
        if (erroredStream != audioStream.get())
            return;

        recreateAudioOutputStream(currentAudioSettings.audioLatency, currentAudioSettings.volume, "restart after error");
        if (audioStream && isAudioRunning) {
            onOutputStreamStarting();
            if (audioStream->requestStart() == oboe::Result::OK)
                AudioDiagnostics::onStreamStarted();
        }
    }

    bool pollAudioOutputXRuns()
    {
        std::unique_lock<std::mutex> lock(audioOutputMutex, std::try_to_lock);
        if (!lock.owns_lock())
            return false;

        if (audioStream)
            AudioDiagnostics::onXRunCount(*audioStream);
        return true;
    }

    // MICROPHONE

    void setupMicInputStream()
    {
        auto callback = std::make_shared<MicInputOboeCallback>(MIC_BUFFER_SIZE, micBufferMutex);
        oboe::AudioStreamBuilder micStreamBuilder;
        micStreamBuilder.setChannelCount(1);
        micStreamBuilder.setFramesPerCallback(1024);
        micStreamBuilder.setSampleRate(48000);
        micStreamBuilder.setFormat(oboe::AudioFormat::I16);
        micStreamBuilder.setFormatConversionAllowed(true);
        micStreamBuilder.setDirection(oboe::Direction::Input);
        micStreamBuilder.setInputPreset(oboe::InputPreset::VoiceRecognition);
        micStreamBuilder.setPerformanceMode(oboe::PerformanceMode::None);
        micStreamBuilder.setSharingMode(oboe::SharingMode::Exclusive);
        micStreamBuilder.setUsage(oboe::Usage::Game);
        micStreamBuilder.setDataCallback(callback);

        oboe::Result micResult = micStreamBuilder.openStream(micInputStream);
        if (micResult != oboe::Result::OK)
        {
            actualMicSource = 1;
            melonDS::Platform::Log(melonDS::Platform::LogLevel::Error, "Failed to init mic audio stream");
            return;
        }

        std::lock_guard<std::mutex> lock(micBufferMutex);
        micInputCallback = callback;
    }

    void cleanupMicInputStream()
    {
        if (micInputStream)
        {
            micInputStream->requestStop();
            micInputStream->close();

            micInputStream = nullptr;

            std::lock_guard<std::mutex> lock(micBufferMutex);
            micInputCallback = nullptr;
        }
    }

    // Call with audioOutputMutex held: the mic records only while audio runs and both the player and the game want it.
    static void applyMicState()
    {
        if (!micInputStream)
            return;
        if (isAudioRunning && actualMicSource == 2 && isMicInputEnabled && isMicOn)
            micInputStream->requestStart();
        else
            micInputStream->requestStop();
    }

    static void requestMicUpdate();

    void userEnableMic()
    {
        isMicInputEnabled = true;
        requestMicUpdate();
    }

    void userDisableMic()
    {
        isMicInputEnabled = false;
        requestMicUpdate();
    }

    void enableMic()
    {
        isMicOn = true;
        requestMicUpdate();
    }

    void disableMic()
    {
        isMicOn = false;
        requestMicUpdate();
    }

    int readMic(s16* data, int maxlength)
    {
        int micSource = actualMicSource;
        if (!isMicInputEnabled)
        {
            micSource = 0;
        }

        if (micSource == 0)
        {
            memset(data, 0, maxlength * sizeof(s16));
            return maxlength;
        }

        int micBufferLength;
        s16* micBuffer;
        int* readPos;

        if (micSource == 2)
        {
            micBufferMutex.lock();
            if (!micInputCallback)
            {
                micBufferMutex.unlock();
                memset(data, 0, maxlength * sizeof(s16));
                return maxlength;
            }
            micBufferLength = MIC_BUFFER_SIZE / sizeof(s16);
            micBuffer = micInputCallback->buffer;
            readPos = &micInputCallback->bufferReadPos;
        }
        else
        {
            micBufferLength = sizeof(mic_blow) / sizeof(s16);
            micBuffer = (s16*) &mic_blow[0];
            readPos = &micBlowReadPos;
        }

        int readlength = 0;
        while (readlength < maxlength)
        {
            int thislen = maxlength - readlength;
            if ((*readPos + thislen) > micBufferLength)
                thislen = micBufferLength - *readPos;

            if (micSource == 2)
            {
                if (thislen > micInputCallback->bufferCount)
                    thislen = micInputCallback->bufferCount;

                micInputCallback->bufferCount -= thislen;
            }

            if (!thislen)
                break;

            memcpy(data, &micBuffer[*readPos], thislen * sizeof(s16));
            data += thislen;
            *readPos += thislen;
            if (*readPos >= micBufferLength)
                *readPos -= micBufferLength;

            readlength += thislen;
        }

        if (micSource == 2)
            micBufferMutex.unlock();

        return readlength;
    }

    // GENERAL

    void setupAudio(AudioSettings audioSettings)
    {
        std::lock_guard<std::mutex> lock(audioOutputMutex);

        // Close old streams first, or a stream is destroyed while its callback still uses it.
        cleanupAudioOutputStream();
        cleanupMicInputStream();

        audioSessionGeneration++;
        isAudioRunning = false;
        isMicOn = false;
        {
            std::lock_guard<std::mutex> fastForwardLock(audioFastForwardMutex);
            isAudioFastForwardActive = false;
            audioFastForwardSpeed = 0;
            audioRateGeneration++;
            muteFastForwardAudio = audioSettings.muteFastForwardAudio;
        }
        AudioDiagnostics::onAudioSessionStart();
        actualMicSource = audioSettings.micSource;
        currentAudioSettings = audioSettings;

        if (audioSettings.soundEnabled)
            setupAudioOutputStream(audioSettings.audioLatency, audioSettings.volume, "setup");

        if (audioSettings.micSource == 2)
            setupMicInputStream();
    }

    // Audio control thread: applies the stream part of a settings change, unless the session ended since the request.
    static void applyAudioSettings(const AudioSettings& audioSettings, uint32_t sessionGeneration)
    {
        std::lock_guard<std::mutex> lock(audioOutputMutex);

        if (sessionGeneration != audioSessionGeneration)
            return;

        if (audioSettings.soundEnabled && audioSettings.volume > 0) {
            if (!audioStream) {
                setupAudioOutputStream(audioSettings.audioLatency, audioSettings.volume, "settings change");
            } else if (currentAudioSettings.audioLatency != audioSettings.audioLatency || currentAudioSettings.volume != audioSettings.volume) {
                // Recreate audio stream with new settings
                recreateAudioOutputStream(audioSettings.audioLatency, audioSettings.volume, "settings change");
            }

            // Never restart a playing stream, because Oboe resets the performance hint session on each start.
            if (audioStream && isAudioRunning && audioStream->getState() != oboe::StreamState::Started)
                startAudioOutputStream(audioSettings.audioLatency, audioSettings.volume);
        } else if (audioStream) {
            cleanupAudioOutputStream();
        }

        int oldMicSource = actualMicSource;
        actualMicSource = audioSettings.micSource;

        // Mic source 2 is the device mic, the only one with a stream
        if (oldMicSource == 2 && audioSettings.micSource != 2) {
            cleanupMicInputStream();
        } else if (oldMicSource != 2 && audioSettings.micSource == 2) {
            setupMicInputStream();
            // The start may have run before this change, so the new stream starts here if audio runs
            applyMicState();
        }

        currentAudioSettings = audioSettings;
    }

    static void startAudioControlThreadOnce();

    void updateAudioSettings(AudioSettings audioSettings)
    {
        startAudioControlThreadOnce();
        // Held over the request too, so two racing callers can't leave the mute of one and the stream settings of the other
        std::lock_guard<std::mutex> fastForwardLock(audioFastForwardMutex);

        // Unmuted mid fast-forward (from the pause menu): trim the ring muted fast-forward filled before unmuting
        if (isAudioFastForwardActive && muteFastForwardAudio && !audioSettings.muteFastForwardAudio) {
            trimActiveOutput();
            muteFastForwardAudio = false;
            audioRateGeneration++;
        } else {
            muteFastForwardAudio = audioSettings.muteFastForwardAudio;
        }

        // The stream calls can block, so the audio control thread makes them; the latest request wins.
        std::lock_guard<std::mutex> lock(audioControlMutex);
        requestedAudioSettings = audioSettings;
        requestedAudioSettingsGeneration = audioSessionGeneration;
        isAudioSettingsPending = true;
        audioControlCondition.notify_one();
    }

    void setAudioFastForwardActive(bool active, float speedMultiplier)
    {
        // Runs on the JNI thread, never in the output callback
        std::lock_guard<std::mutex> lock(audioFastForwardMutex);

        // Unlimited fast-forward is stored as 0, whatever the caller passed
        float speed = active && speedMultiplier > 0 ? speedMultiplier : 0;
        bool wasActive = isAudioFastForwardActive.load(std::memory_order_relaxed);
        // This runs again on activity recreation and config updates, and must keep the drift control state.
        if (active == wasActive && speed == audioFastForwardSpeed.load(std::memory_order_relaxed))
            return;

        // Fast-forward ending leaves the ring full, so trim before the state changes, then restart the drift control.
        trimActiveOutput();
        audioFastForwardSpeed = speed;
        isAudioFastForwardActive = active;
        audioRateGeneration++;
        // A fast-forward frame's audio lands after the trim above, so the emulator thread trims once more after it.
        if (wasActive && !active)
            // Release: the emulator thread that sees the flag also sees the fast-forward state stored above
            isAudioTrimAfterFramePending.store(true, std::memory_order_release);
    }


    void runPendingAudioOutputTrim(EmulatorCore& instance)
    {
        if (!isAudioTrimAfterFramePending.load(std::memory_order_relaxed)) [[likely]]
            return;
        // Acquire pairs with the release in setAudioFastForwardActive()
        if (!isAudioTrimAfterFramePending.exchange(false, std::memory_order_acquire))
            return;

        // Fast-forward was turned back on meanwhile: its own trim already ran
        if (isAudioFastForwardActive.load(std::memory_order_relaxed))
            return;

        // Normal frames can push the ring to ~1500, so only trim a ring still overfull from fast-forward.
        if (!areAudioOutputTrimsEnabled.load(std::memory_order_relaxed))
            return;
        if (instance.trimAudioOutput(OboeCallback::TRIM_THRESHOLD_FRAMES + POST_FRAME_TRIM_EXTRA_FRAMES, OboeCallback::TRIM_KEEP_FRAMES) > 0)
            audioRateGeneration++;
    }

    uint32_t requestAudioOutputTrimBeforeFrame()
    {
        return audioTrimBeforeFrameRequest.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    bool isAudioOutputTrimBeforeFrameDone(uint32_t request)
    {
        // Acquire pairs with the release in runAudioOutputTrimBeforeFrame(), so the callback sees the trimmed ring
        return audioTrimBeforeFrameDone.load(std::memory_order_acquire) == request;
    }

    void runAudioOutputTrimBeforeFrame(EmulatorCore& instance)
    {
        // Only this thread writes the done value
        uint32_t request = audioTrimBeforeFrameRequest.load(std::memory_order_relaxed);
        if (request == audioTrimBeforeFrameDone.load(std::memory_order_relaxed)) [[likely]]
            return;

        // The frame start is the ring's low point and priming filled the AAudio buffer, so the fill stays near here.
        if (areAudioOutputTrimsEnabled.load(std::memory_order_relaxed))
        {
            int droppedFrames = instance.trimAudioOutput(OboeCallback::TRIM_BEFORE_FRAME_KEEP_FRAMES, OboeCallback::TRIM_BEFORE_FRAME_KEEP_FRAMES);
            if (droppedFrames > 0)
                AudioDiagnostics::onPrimeTrim(droppedFrames);
        }
        audioTrimBeforeFrameDone.store(request, std::memory_order_release);
    }

    // Called from the real-time output callback, so it must stay lock-free
    bool shouldMuteAudioOutput()
    {
        return isAudioFastForwardActive.load(std::memory_order_relaxed) && muteFastForwardAudio.load(std::memory_order_relaxed);
    }

    bool isAudioFastForwarding()
    {
        return isAudioFastForwardActive.load(std::memory_order_relaxed);
    }

    float getAudioFastForwardSpeed()
    {
        return audioFastForwardSpeed.load(std::memory_order_relaxed);
    }

    uint32_t getAudioRateGeneration()
    {
        // Acquire pairs with the (sequentially consistent) increments, which all come after the state they announce was stored
        return audioRateGeneration.load(std::memory_order_acquire);
    }

    uint32_t getAudioStartGeneration()
    {
        return audioStartGeneration.load(std::memory_order_relaxed);
    }

    void setAudioActiveInstance(std::shared_ptr<EmulatorCore> instance)
    {
        std::lock_guard<std::mutex> lock(audioOutputMutex);

        {
            std::lock_guard<std::mutex> fastForwardLock(audioFastForwardMutex);
            activeInstance = instance;
        }
        if (outputCallback)
            outputCallback->activeInstance = activeInstance;
    }

    void cleanupAudio()
    {
        std::lock_guard<std::mutex> lock(audioOutputMutex);

        audioSessionGeneration++;
        isAudioRunning = false;
        {
            std::lock_guard<std::mutex> fastForwardLock(audioFastForwardMutex);
            isAudioFastForwardActive = false;
            audioFastForwardSpeed = 0;
            audioRateGeneration++;
            muteFastForwardAudio = false;
        }
        // Forget the settings so that startAudio() doesn't reopen a stream with no emulator to feed it
        currentAudioSettings = { };
        cleanupAudioOutputStream();
        cleanupMicInputStream();
        // Drop the instance reference so a late trim cannot destroy it on the wrong thread.
        std::lock_guard<std::mutex> fastForwardLock(audioFastForwardMutex);
        activeInstance.reset();
    }

    static void startAudio(uint32_t sessionGeneration)
    {
        std::lock_guard<std::mutex> lock(audioOutputMutex);

        // A start asked for before cleanupAudio() must not start the next session's stream
        if (sessionGeneration != audioSessionGeneration)
            return;

        // A resumed stream primes again, and its callback trims the ring when priming ends
        isAudioRunning = true;

        // Retry now, because a failed background reopen after a disconnect would leave audio off for the session.
        if (!audioStream && currentAudioSettings.soundEnabled && currentAudioSettings.volume > 0)
            setupAudioOutputStream(currentAudioSettings.audioLatency, currentAudioSettings.volume, "reopen on start");

        startAudioOutputStream(currentAudioSettings.audioLatency, currentAudioSettings.volume);

        applyMicState();
    }

    static void pauseAudio(uint32_t sessionGeneration)
    {
        std::lock_guard<std::mutex> lock(audioOutputMutex);

        if (sessionGeneration != audioSessionGeneration)
            return;

        isAudioRunning = false;

        if (audioStream) {
            audioStream->requestPause();
            AudioDiagnostics::onStreamPaused();
        }

        applyMicState();
    }

    static void updateMicStream()
    {
        std::lock_guard<std::mutex> lock(audioOutputMutex);
        applyMicState();
    }

    // Applies the latest run, settings and mic requests; never returns, so the thread is detached.
    [[noreturn]] static void runAudioControlThread()
    {
        std::unique_lock<std::mutex> lock(audioControlMutex);
        while (true) {
            audioControlCondition.wait(lock, [] { return isAudioRunPending || isMicUpdatePending || isAudioSettingsPending; });
            bool isRunChanged = isAudioRunPending;
            bool isMicChanged = isMicUpdatePending;
            bool isSettingsChanged = isAudioSettingsPending;
            isAudioRunPending = false;
            isMicUpdatePending = false;
            isAudioSettingsPending = false;
            bool shouldRun = isAudioRunRequested;
            uint32_t sessionGeneration = requestedAudioSessionGeneration;
            AudioSettings audioSettings = requestedAudioSettings;
            uint32_t settingsSessionGeneration = requestedAudioSettingsGeneration;
            lock.unlock();
            // Pause before and start after the settings, so a stream the settings recreate is never started only to be paused
            if (isRunChanged && !shouldRun)
                pauseAudio(sessionGeneration);
            if (isSettingsChanged)
                applyAudioSettings(audioSettings, settingsSessionGeneration);
            if (isRunChanged && shouldRun)
                startAudio(sessionGeneration);
            if (isMicChanged)
                updateMicStream();
            lock.lock();
        }
    }

    static void startAudioControlThreadOnce()
    {
        static std::once_flag audioControlThreadStarted;
        std::call_once(audioControlThreadStarted, [] { std::thread(runAudioControlThread).detach(); });
    }

    void requestAudioRunning(bool shouldRun)
    {
        startAudioControlThreadOnce();
        std::lock_guard<std::mutex> lock(audioControlMutex);
        isAudioRunRequested = shouldRun;
        requestedAudioSessionGeneration = audioSessionGeneration;
        isAudioRunPending = true;
        audioControlCondition.notify_one();
    }

    // The mic stream can block like the output stream, so the UI and emulator threads leave its start and stop to the audio control thread.
    static void requestMicUpdate()
    {
        startAudioControlThreadOnce();
        std::lock_guard<std::mutex> lock(audioControlMutex);
        isMicUpdatePending = true;
        audioControlCondition.notify_one();
    }
}