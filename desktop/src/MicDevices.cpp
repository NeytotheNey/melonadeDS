#include "MicDevices.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>
#include <vector>

#include <SDL.h>
#ifdef _WIN32
#include <objbase.h>
#endif

namespace Frontend
{

namespace
{

using Clock = std::chrono::steady_clock;

class SystemMic : public MicDevice
{
public:
    bool Open(MicRing& ring) override
    {
#ifdef _WIN32
        // SDL's WASAPI calls need it on the thread that opens; a second call does nothing
        (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
        SDL_AudioSpec wanted {}, have {};
        wanted.freq = MicRing::INPUT_RATE;
        wanted.format = AUDIO_S16SYS;
        wanted.channels = 1;
        wanted.samples = 512;
        wanted.callback = [](void* userdata, Uint8* stream, int length)
        {
            static_cast<MicRing*>(userdata)->Write((const int16_t*)stream, length / (int)sizeof(int16_t));
        };
        wanted.userdata = &ring;
        Device = SDL_OpenAudioDevice(nullptr, 1, &wanted, &have, 0);
        if (!Device)
        {
            fprintf(stderr, "microphone: %s\n", SDL_GetError());
            return false;
        }
        SDL_PauseAudioDevice(Device, 0);
        return true;
    }

    void Close() override
    {
        SDL_CloseAudioDevice(Device);
        Device = 0;
    }

    // SDL stops a device that was unplugged
    bool Check(MicRing&) override { return SDL_GetAudioDeviceStatus(Device) != SDL_AUDIO_STOPPED; }

    int CheckMs() const override { return 500; }

private:
    SDL_AudioDeviceID Device = 0;
};

class WavMic : public MicDevice
{
public:
    explicit WavMic(std::vector<int16_t> samples) : Samples(std::move(samples)) {}

    bool Open(MicRing&) override
    {
        Position = 0;
        Last = Clock::now();
        return true;
    }
    void Close() override {}
    bool Check(MicRing& ring) override
    {
        // a run that was held up skips the rest
        constexpr int64_t MAX_WRITE = MicRing::INPUT_RATE / 10;
        auto now = Clock::now();
        int64_t due = std::chrono::duration_cast<std::chrono::microseconds>(now - Last).count() * MicRing::INPUT_RATE / 1000000;
        Last = now;
        for (due = std::min(due, MAX_WRITE); due > 0;)
        {
            int length = (int)std::min<int64_t>(due, Samples.size() - Position);
            ring.Write(Samples.data() + Position, length);
            Position = (Position + length) % Samples.size();
            due -= length;
        }
        return true;
    }
    int CheckMs() const override { return 10; }

private:
    std::vector<int16_t> Samples;
    size_t Position = 0;
    Clock::time_point Last;
};

}

std::unique_ptr<MicDevice> MakeSystemMic()
{
    return std::make_unique<SystemMic>();
}

std::unique_ptr<MicDevice> MakeWavMic(const std::string& path)
{
    SDL_AudioSpec spec {};
    Uint8* data = nullptr;
    Uint32 length = 0;
    if (!SDL_LoadWAV(path.c_str(), &spec, &data, &length))
    {
        fprintf(stderr, "--mic-wav %s: %s\n", path.c_str(), SDL_GetError());
        return nullptr;
    }
    std::vector<int16_t> samples;
    if (SDL_AudioStream* stream = SDL_NewAudioStream(spec.format, spec.channels, spec.freq, AUDIO_S16SYS, 1, MicRing::INPUT_RATE))
    {
        if (SDL_AudioStreamPut(stream, data, (int)length) == 0 && SDL_AudioStreamFlush(stream) == 0)
        {
            samples.resize(std::max(SDL_AudioStreamAvailable(stream), 0) / sizeof(int16_t));
            int got = SDL_AudioStreamGet(stream, samples.data(), (int)(samples.size() * sizeof(int16_t)));
            samples.resize(std::max(got, 0) / sizeof(int16_t));
        }
        SDL_FreeAudioStream(stream);
    }
    SDL_FreeWAV(data);
    if (samples.empty())
    {
        fprintf(stderr, "--mic-wav %s: there's no sound in it\n", path.c_str());
        return nullptr;
    }
    printf("microphone: %s in place of the device (%.1f s)\n", path.c_str(), samples.size() / (double)MicRing::INPUT_RATE);
    return std::make_unique<WavMic>(std::move(samples));
}

}
