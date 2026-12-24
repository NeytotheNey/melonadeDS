// The sleep watch's parts that need no logind: the sound card's buffer, and a run without a system bus
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "SleepWatch.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

// a /proc/asound of its own, gone with the test
struct TestCards
{
    fs::path Dir = fs::temp_directory_path() / "melonade-asound-test";
    TestCards() { fs::remove_all(Dir); }
    ~TestCards() { fs::remove_all(Dir); }
    void Add(const std::string& sub, const std::string& hwParams)
    {
        fs::create_directories(Dir / sub);
        std::ofstream(Dir / sub / "hw_params") << hwParams;
    }
    int LongestMs() const { return LongestCardBufferMs(Dir.string()); }
};

std::string HwParams(const std::string& rate, const std::string& frames)
{
    return "access: MMAP_INTERLEAVED\nformat: S32_LE\nsubformat: STD\nchannels: 2\nrate: " + rate + "\nperiod_size: 1024\nbuffer_size: " + frames + "\n";
}

}

TEST(SleepWatch, theLongestBufferOfThePlayingCardsCounts)
{
    TestCards cards;
    CHECK_EQ(0, cards.LongestMs());
    cards.Add("card0/pcm3p/sub0", "closed\n");
    CHECK_EQ(0, cards.LongestMs());
    cards.Add("card1/pcm0p/sub0", HwParams("48000 (48000/1)", "32768"));
    cards.Add("card2/pcm0p/sub0", HwParams("44100 (44100/1)", "4410"));
    // a capture stream plays nothing
    cards.Add("card1/pcm0c/sub0", HwParams("48000 (48000/1)", "65536"));
    CHECK_EQ(682, cards.LongestMs());
}

TEST(SleepWatch, aSizeThatMakesNoSenseIsBounded)
{
    TestCards cards;
    cards.Add("card0/pcm0p/sub0", HwParams("0", "32768"));
    CHECK_EQ(0, cards.LongestMs());
    cards.Add("card0/pcm0p/sub0", HwParams("8000", "2147483647"));
    CHECK_EQ(2000, cards.LongestMs());
}

TEST(SleepWatch, withoutASystemBusItEndsAtOnce)
{
    setenv("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent/bus", 1);
    bool isCalled = false;
    SleepWatch watch;
    auto start = std::chrono::steady_clock::now();
    watch.Start({[&] { isCalled = true; }, [] { return true; }, [&] { isCalled = true; }});
    watch.Stop();
    unsetenv("DBUS_SYSTEM_BUS_ADDRESS");
    CHECK(!isCalled);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(1));
}

}
