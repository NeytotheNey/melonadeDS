#pragma once

#include <SDL.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "AudioDriftController.h"

namespace MelonDSAndroid { class MelonInstance; }

namespace Frontend
{

class AudioOutput
{
public:
    struct Config
    {
        bool Enabled = true;
        int Volume = 256;               // 0-256, the app's volume
        std::string Latency = "medium"; // low, medium, high: the callback's size (256, 512, 1024 frames) and the target fill
        bool MuteFastForward = true;
    };

    static constexpr int kRingFrames = 8192;
    static constexpr int FADE_FRAMES = 72;

    ~AudioOutput();
    // Opens or closes the device for [config]; a running stream reopens only when latency changes.
    void Apply(const Config& config);
    // the device and the --audio-wav file closed
    void Close();
    bool IsOpen() const { return Device != 0; }

    // the game it plays (null: none, silence); waits for a callback that's running to finish, so the instance can go right after
    void SetInstance(MelonDSAndroid::MelonInstance* instance);
    // the game paused (a menu over it) or going again: paused, the callback fades out and plays silence; going again, it primes first
    void SetRunning(bool running);
    // UI thread, each pass of the frame loop: pauses the device once the callback faded out, so the sound server and hardware can sleep
    void PauseWhenSilent();
    // any thread: how long the callback has played only silence, in ms; long since without a device
    int64_t SilentForMs() const;
    // fast forward on or off at [speed] (0 or less: unlimited), as the app's setAudioFastForwardActive
    void SetFastForward(bool active, float speed);

    // emulator thread, before and after each frame: the frame's sound into the ring
    void BeforeFrame(MelonDSAndroid::MelonInstance& instance);
    void AfterFrame(MelonDSAndroid::MelonInstance& instance);

    // --audio-wav FILE: everything the callback plays, before the volume, as a 48 kHz 16-bit stereo WAV (debugging)
    void RecordTo(const std::string& path);
    // --audio-log: once a second, from the UI thread: the ring's fill, its filtered fill, the ratio, the underruns and overflows
    void PrintStats();
    // --audio-trace FILE: the ring's fill at each callback (before it reads) and at each frame's start and end, with the times (CSV)
    void TraceTo(const std::string& path);

private:
    static void SDLCALL Callback(void* userdata, Uint8* stream, int len);
    void Fill(Sint16* samples, int numFrames);
    int RingFill() const { return (int)(WriteCount.load(std::memory_order_acquire) - ReadCount.load(std::memory_order_relaxed)); }
    // the callback's: frames out of the ring (fewer when it has fewer), or dropped
    int ReadRing(Sint16* out, int frames);
    void DropRing(int frames);
    void ApplyFades(Sint16* samples, int numRead, int numFrames);
    void UpdateSkew(MelonDSAndroid::MelonInstance& instance, int numFrames, bool canSteer, int fill);
    // a trim the callback runs at its next call: the ring down to [keep] when it holds more than [threshold]
    void RequestTrim(int threshold, int keep);
    void CloseDevice();
    void CloseWav();
    void Unpause();

    // written by Apply() on the UI thread, read by the emulator thread too (IsOpen, the trims after a frame)
    std::atomic<SDL_AudioDeviceID> Device = 0;
    Config Current;
    // the device paused by PauseWhenSilent; UI thread
    bool DevicePaused = false;
    int SampleRate = 48000;
    std::atomic<int> Target = 2000;

    // the ring: the emulator thread writes, the callback reads
    std::vector<Sint16> Ring = std::vector<Sint16>(kRingFrames * 2);
    std::atomic<uint64_t> WriteCount = 0, ReadCount = 0;
    std::vector<Sint16> Scratch = std::vector<Sint16>(2048 * 2);

    // shared with the callback
    std::atomic<MelonDSAndroid::MelonInstance*> Instance = nullptr;
    std::atomic_bool Running = false;
    std::atomic_bool FastForward = false;
    std::atomic_bool MuteFastForward = true;
    std::atomic<float> FastForwardSpeed = 0;
    std::atomic<int> Volume = 256;
    std::atomic<uint32_t> RateGeneration = 0;
    std::atomic<uint32_t> StartGeneration = 0;
    std::atomic<uint64_t> TrimRequest = 0;
    std::atomic_bool TrimAfterFramePending = false;
    // since when (monotonicNanos) the callback had no game or a paused one and had faded out to silence; 0 while it hasn't
    std::atomic<int64_t> SilentSinceNs = 0;

    // the callback's own
    AudioDriftController Drift;
    const MelonDSAndroid::MelonInstance* DriftInstance = nullptr;
    uint32_t DriftRateGeneration = 0;
    bool DriftSteering = false;
    const MelonDSAndroid::MelonInstance* PrimeInstance = nullptr;
    uint32_t PrimeStartGeneration = 0;
    bool Primed = false;
    bool Repriming = false;
    Sint16 LastFrame[2] = {0, 0};
    int FadeGain = 0;

    // the stats
    std::atomic<int> StatFill = 0;
    std::atomic<int> StatFiltered = 0;
    std::atomic<double> StatSkew = 1.0;
    std::atomic<int> StatUnderrunFrames = 0;
    std::atomic<int> StatReprimes = 0;
    std::atomic<int> StatCallbacks = 0;
    std::atomic<int> StatMinFill = 1 << 30;
    std::atomic<int> StatMaxFill = 0;
    std::atomic<int> StatOverflowFrames = 0;

    struct TracePoint { double Ms; int Fill; char Who; };
    std::vector<TracePoint> CallbackTrace, FrameTrace;
    std::string TracePath;
    bool Tracing = false;

    FILE* Wav = nullptr;
    uint32_t WavBytes = 0;
    std::string WavPath;
};

}
