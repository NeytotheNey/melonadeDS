// The microphone's sources, its device's opening and closing, and its ring, with a made-up device
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

#include "MicInput.h"
#include "Test.h"

using namespace Frontend;
using std::chrono::milliseconds;

namespace
{

struct DeviceLog
{
    std::atomic<int> Opened = 0, Closed = 0;
    std::atomic_bool CanOpen = true, IsAlive = true, Hangs = false, IsOpening = false;
    std::atomic<MicRing*> Ring = nullptr;
};

class FakeDevice : public MicDevice
{
public:
    explicit FakeDevice(std::shared_ptr<DeviceLog> log) : Log(std::move(log)) {}
    bool Open(MicRing& ring) override
    {
        Log->IsOpening = true;
        while (Log->Hangs)
            std::this_thread::sleep_for(milliseconds(1));
        if (!Log->CanOpen)
            return false;
        Log->Ring = &ring;
        Log->Opened++;
        return true;
    }
    void Close() override { Log->Closed++; }
    bool Check(MicRing&) override { return Log->IsAlive; }
    int CheckMs() const override { return 1; }

private:
    std::shared_ptr<DeviceLog> Log;
};

bool Soon(const std::function<bool()>& isTrue)
{
    for (int i = 0; i < 2000; i++)
    {
        if (isTrue())
            return true;
        std::this_thread::sleep_for(milliseconds(1));
    }
    return false;
}

// a pass of the main loop after the core read the microphone
void ReadAndUpdate(MicInput& mic, bool isRunning, int64_t nowMs)
{
    int16_t sample = 0;
    (void)mic.Read(&sample, 1);
    mic.Update(isRunning, nowMs);
}

// long enough for the device's thread to do what it shouldn't
void Settle() { std::this_thread::sleep_for(milliseconds(30)); }

bool IsSilent(const std::vector<int16_t>& samples)
{
    for (int16_t sample : samples)
    {
        if (sample != 0)
            return false;
    }
    return true;
}

}

TEST(MicInput, noneIsSilentAndBlowIsLoud)
{
    MicInput mic(nullptr);
    std::vector<int16_t> samples(1536, 5);
    CHECK_EQ(1536, mic.Read(samples.data(), 1536));
    CHECK(IsSilent(samples));
    mic.SetSource(MicInput::BLOW);
    int loudest = 0;
    // past the sound's end, where it starts over
    for (int i = 0; i < 100; i++)
    {
        CHECK_EQ(1536, mic.Read(samples.data(), 1536));
        for (int16_t sample : samples)
            loudest = std::max(loudest, std::abs((int)sample));
    }
    CHECK(loudest > 20000);
    mic.SetEnabled(false);
    mic.Read(samples.data(), 1536);
    CHECK(IsSilent(samples));
}

TEST(MicInput, aGamesOwnSourceWinsUntilItEnds)
{
    MicInput mic(nullptr);
    std::vector<int16_t> samples(512);
    mic.SetSource(MicInput::BLOW);
    mic.SetGameSource(MicInput::NONE);
    mic.Read(samples.data(), 512);
    CHECK(IsSilent(samples));
    // the setting changed in the menu meanwhile
    mic.SetSource(MicInput::BLOW);
    mic.Read(samples.data(), 512);
    CHECK(IsSilent(samples));
    mic.SetEnabled(false);
    mic.EndGame();
    CHECK(mic.IsEnabled());
    mic.Read(samples.data(), 512);
    CHECK(!IsSilent(samples));
}

TEST(MicInput, theDeviceIsOnlyOpenWhileARunningGameListens)
{
    auto log = std::make_shared<DeviceLog>();
    MicInput mic(std::make_unique<FakeDevice>(log));
    // not for blow, not without a read, not for a paused game
    mic.SetSource(MicInput::BLOW);
    mic.Start();
    ReadAndUpdate(mic, true, 0);
    mic.SetSource(MicInput::DEVICE);
    mic.Update(true, 10);
    ReadAndUpdate(mic, false, 20);
    mic.Update(true, 25);
    Settle();
    CHECK_EQ(0, log->Opened.load());

    ReadAndUpdate(mic, true, 30);
    CHECK(Soon([&] { return log->Opened == 1; }));
    // a short break keeps it, a longer one doesn't
    mic.Stop();
    mic.Update(true, 40);
    mic.Update(true, 30 + MicInput::LINGER_MS - 1);
    Settle();
    CHECK_EQ(0, log->Closed.load());
    mic.Update(true, 30 + MicInput::LINGER_MS);
    CHECK(Soon([&] { return log->Closed == 1; }));

    // a pause, the player's switch and another source close it at once
    int opened = 1;
    for (int way = 0; way < 3; way++)
    {
        mic.Start();
        ReadAndUpdate(mic, true, 5000);
        opened++;
        CHECK(Soon([&] { return log->Opened == opened; }));
        if (way == 1)
            mic.SetEnabled(false);
        if (way == 2)
            mic.SetSource(MicInput::NONE);
        ReadAndUpdate(mic, way != 0, 5001);
        CHECK(Soon([&] { return log->Closed == opened; }));
        mic.SetEnabled(true);
    }
    mic.SetSource(MicInput::DEVICE);
    ReadAndUpdate(mic, true, 6000);
    CHECK(Soon([&] { return log->Opened == 5; }));
    CHECK(mic.Close(milliseconds(2000)));
    CHECK_EQ(5, log->Closed.load());
}

// a DS that sleeps with its lid closed neither reads the microphone nor stops it
TEST(MicInput, aGameThatStoppedReadingWithoutAStopClosesTheDevice)
{
    auto log = std::make_shared<DeviceLog>();
    MicInput mic(std::make_unique<FakeDevice>(log));
    mic.SetSource(MicInput::DEVICE);
    mic.Start();
    mic.Update(true, 0);
    Settle();
    CHECK_EQ(0, log->Opened.load());
    // slow frames, more than a second apart
    int64_t now = 0;
    for (int i = 0; i < 5; i++)
        ReadAndUpdate(mic, true, now += 1200);
    CHECK(Soon([&] { return log->Opened == 1; }));
    Settle();
    CHECK_EQ(0, log->Closed.load());
    // the loop itself stood still for long while the game read on
    ReadAndUpdate(mic, true, now += 60000);
    Settle();
    CHECK_EQ(0, log->Closed.load());
    for (int pass = 0; pass < 100; pass++)
        mic.Update(true, now + pass * 16);
    CHECK(Soon([&] { return log->Closed == 1; }));
    // the lid open again
    ReadAndUpdate(mic, true, now + 9000);
    CHECK(Soon([&] { return log->Opened == 2; }));
}

TEST(MicInput, aMissingDeviceIsSilentAndTriedAgainWhenOneComes)
{
    auto log = std::make_shared<DeviceLog>();
    log->CanOpen = false;
    MicInput mic(std::make_unique<FakeDevice>(log));
    mic.SetSource(MicInput::DEVICE);
    mic.Start();
    ReadAndUpdate(mic, true, 0);
    CHECK(Soon([&] { return mic.TakeFailure(); }));
    CHECK(!mic.TakeFailure());
    std::vector<int16_t> samples(256, 5);
    CHECK_EQ(256, mic.Read(samples.data(), 256));
    CHECK(IsSilent(samples));
    log->CanOpen = true;
    ReadAndUpdate(mic, true, 10);
    Settle();
    CHECK_EQ(0, log->Opened.load());
    mic.OnDeviceAdded();
    CHECK(Soon([&] { return log->Opened == 1; }));
}

TEST(MicInput, aFailureIsToldOnceAGameAndAgainForANewDevice)
{
    auto log = std::make_shared<DeviceLog>();
    log->CanOpen = false;
    MicInput mic(std::make_unique<FakeDevice>(log));
    mic.SetSource(MicInput::DEVICE);
    // a menu opened and closed between: tried again each time, told the first time
    auto isTriedAgain = [&]
    {
        mic.Update(false, 0);
        Settle();
        log->IsOpening = false;
        ReadAndUpdate(mic, true, 0);
        bool isTried = Soon([&] { return log->IsOpening.load(); });
        Settle();
        return isTried;
    };
    CHECK(isTriedAgain());
    CHECK(mic.TakeFailure());
    CHECK(isTriedAgain() && isTriedAgain());
    CHECK(!mic.TakeFailure());
    mic.OnDeviceAdded();
    CHECK(Soon([&] { return mic.TakeFailure(); }));
    CHECK(isTriedAgain());
    CHECK(!mic.TakeFailure());
    mic.EndGame();
    CHECK(isTriedAgain());
    CHECK(mic.TakeFailure());
}

TEST(MicInput, anUnpluggedDeviceIsReplacedOrGivenUp)
{
    auto log = std::make_shared<DeviceLog>();
    MicInput mic(std::make_unique<FakeDevice>(log));
    mic.SetSource(MicInput::DEVICE);
    mic.Start();
    ReadAndUpdate(mic, true, 0);
    CHECK(Soon([&] { return log->Opened == 1; }));
    mic.OnDeviceRemoved();
    CHECK(Soon([&] { return log->Opened == 2; }));
    CHECK_EQ(1, log->Closed.load());
    // it stops by itself, and there's no other
    log->CanOpen = false;
    log->IsAlive = false;
    CHECK(Soon([&] { return mic.TakeFailure(); }));
    CHECK_EQ(2, log->Closed.load());
    Settle();
    CHECK_EQ(2, log->Opened.load());
}

TEST(MicInput, aDeviceThatHangsHoldsNothingUp)
{
    auto log = std::make_shared<DeviceLog>();
    log->Hangs = true;
    {
        MicInput mic(std::make_unique<FakeDevice>(log));
        mic.SetSource(MicInput::DEVICE);
        mic.Start();
        ReadAndUpdate(mic, true, 0);
        CHECK(Soon([&] { return log->IsOpening.load(); }));
        // these come back though Open doesn't
        std::vector<int16_t> samples(256, 5);
        for (int i = 0; i < 100; i++)
        {
            CHECK_EQ(256, mic.Read(samples.data(), 256));
            CHECK(IsSilent(samples));
            mic.Update(i % 2 == 0, i);
        }
        CHECK(!mic.Close(milliseconds(20)));
    }
    // the thread left behind ends without the MicInput
    log->Hangs = false;
    CHECK(Soon([&] { return log->Opened == 1 && log->Closed == 1; }));
}

TEST(MicInput, aStateLoadKeepsTheSoundAndLostSoundTurnsSilent)
{
    auto log = std::make_shared<DeviceLog>();
    MicInput mic(std::make_unique<FakeDevice>(log));
    mic.SetSource(MicInput::DEVICE);
    mic.Start();
    ReadAndUpdate(mic, true, 0);
    CHECK(Soon([&] { return log->Ring != nullptr; }));
    std::vector<int16_t> sound(480, 1000), samples(1024);
    log->Ring.load()->Write(sound.data(), 480);
    CHECK(Soon([&] { mic.Start(); return mic.Read(samples.data(), 100) == 100 && samples[50] == 1000; }));
    while (mic.Read(samples.data(), 1024) != 0)
        ;
    // nothing for a moment, then silence
    int reads = 1;
    while (mic.Read(samples.data(), 1) == 0)
        reads++;
    CHECK(reads > 1000 && reads < 10000);
    CHECK_EQ(1024, mic.Read(samples.data(), 1024));
    CHECK(IsSilent(samples));
}

TEST(MicRing, resamplesWithoutGapsBetweenWrites)
{
    // a 1000 Hz tone in uneven pieces: the same tone comes out at the core's rate
    MicRing ring;
    std::vector<int16_t> tone(9600), out;
    for (size_t i = 0; i < tone.size(); i++)
        tone[i] = (int16_t)std::lround(10000 * std::sin(2 * M_PI * 1000 * i / MicRing::INPUT_RATE));
    const int sizes[] = {512, 1, 333, 480, 2, 1024};
    size_t place = 0;
    for (int i = 0; place < tone.size(); i++)
    {
        int length = std::min<int>(sizes[i % 6], tone.size() - place);
        ring.Write(tone.data() + place, length);
        place += length;
        std::vector<int16_t> part(2048);
        part.resize(ring.Read(part.data(), 2048));
        out.insert(out.end(), part.begin(), part.end());
    }
    CHECK_NEAR((float)(9600 * MicRing::OUTPUT_RATE / MicRing::INPUT_RATE), (float)out.size(), 1.5f);
    for (size_t i = 1; i < out.size(); i++)
        CHECK_NEAR((float)(10000 * std::sin(2 * M_PI * 1000 * (i / MicRing::OUTPUT_RATE - 1. / MicRing::INPUT_RATE))), (float)out[i], 25.f);
}

TEST(MicRing, aFullOneDropsAndAReaderThatFellBehindGetsTheNewest)
{
    MicRing ring;
    std::vector<int16_t> samples(MicRing::CAPACITY * 2);
    for (size_t i = 0; i < samples.size(); i++)
        samples[i] = (int16_t)i;
    ring.Write(samples.data(), (int)samples.size());
    std::vector<int16_t> out(MicRing::CAPACITY * 2);
    CHECK_EQ(512, ring.Read(out.data(), 512));
    // the last ones that fit, a little under the capacity's own number for the rate
    CHECK(out[511] > MicRing::CAPACITY - 10 && out[511] < MicRing::CAPACITY + 60);
    CHECK_EQ(0, ring.Read(out.data(), 512));
    ring.Write(samples.data(), 100);
    ring.Clear();
    CHECK_EQ(0, ring.Read(out.data(), 512));
}

// what the recording thread and the emulator thread do at the same time
TEST(MicRing, twoThreadsKeepTheOrder)
{
    constexpr int BLOCKS = 100, BLOCK = 300;
    MicRing ring;
    // relaxed, so it orders nothing for the ring
    std::atomic_int taken = 0;
    std::thread writer([&]
    {
        std::vector<int16_t> ramp(BLOCK);
        for (int i = 0; i < BLOCKS; i++)
        {
            // the reader's pace, not the clock's: never so far ahead that the ring drops or skips samples
            while (i * BLOCK - taken.load(std::memory_order_relaxed) > 1500)
                std::this_thread::yield();
            for (int j = 0; j < BLOCK; j++)
                ramp[j] = (int16_t)(i * BLOCK + j);
            ring.Write(ramp.data(), BLOCK);
        }
    });
    // the first place past the last block isn't written
    const int expected = (int)std::ceil(BLOCKS * BLOCK * MicRing::OUTPUT_RATE / MicRing::INPUT_RATE);
    std::vector<int16_t> out(64);
    int last = 0, bad = 0;
    auto start = std::chrono::steady_clock::now();
    while (taken.load(std::memory_order_relaxed) < expected && std::chrono::steady_clock::now() - start < std::chrono::seconds(30))
    {
        int count = ring.Read(out.data(), 64);
        for (int i = 0; i < count; i++)
        {
            // each sample is the one before plus the rates' ratio, 1.005, rounded
            bad += out[i] < last || out[i] > last + 2;
            last = out[i];
        }
        taken.fetch_add(count, std::memory_order_relaxed);
        if (count == 0)
            std::this_thread::yield();
    }
    // the writer's wait ends even when samples got lost
    int total = taken.exchange(BLOCKS * BLOCK, std::memory_order_relaxed);
    writer.join();
    CHECK_EQ(0, bad);
    CHECK_EQ(expected, total);
    CHECK(last > 29990);
    CHECK_EQ(0, ring.Read(out.data(), 64));
}
