// The sleep watch without logind: what its messages do, the game's side of a sleep, the sound card's buffer, and a run without a system bus
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include <fcntl.h>
#include <unistd.h>

#include "SleepHold.h"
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

namespace
{

// a session whose hooks count their calls; a lock is a pipe's write end, as logind's is
struct TestSession
{
    int Sleeps = 0, Wakes = 0, Asked = 0;
    bool IsReady = true;
    std::atomic_bool IsStopping = false;
    SleepWatch::Hooks Hooks {[this] { Sleeps++; }, [this] { return IsReady; }, [this] { Wakes++; }};
    SleepSession Session {Hooks, IsStopping, [this] { Asked++; }};
    int ReadEnd = -1;

    ~TestSession() { CloseReadEnd(); }
    void CloseReadEnd()
    {
        if (ReadEnd >= 0)
            close(ReadEnd);
        ReadEnd = -1;
    }
    void GiveLock()
    {
        int ends[2] = {-1, -1};
        if (pipe2(ends, O_CLOEXEC | O_NONBLOCK) != 0)
            return;
        CloseReadEnd();
        ReadEnd = ends[0];
        Session.OnLock(ends[1]);
    }
    // the pipe reads as ended once its write end is closed, as it does for logind
    bool IsLockHeld() const
    {
        char byte;
        return ReadEnd >= 0 && read(ReadEnd, &byte, 1) < 0;
    }
};

using Step = SleepHold::Step;

}

TEST(SleepWatch, eachSleepLetsGoOfTheLockAndEachWakeAsksForANewOne)
{
    TestSession test;
    test.GiveLock();
    CHECK(test.IsLockHeld());
    test.Session.OnPrepareForSleep(true);
    CHECK_EQ(1, test.Sleeps);
    CHECK(!test.IsLockHeld());
    test.Session.OnPrepareForSleep(false);
    CHECK_EQ(1, test.Wakes);
    CHECK_EQ(1, test.Asked);
    test.GiveLock();
    test.Session.OnPrepareForSleep(true);
    CHECK_EQ(2, test.Sleeps);
    CHECK(!test.IsLockHeld());
}

TEST(SleepWatch, aRepeatedSleepAndAWakeWithoutOneDoNothing)
{
    TestSession test;
    test.GiveLock();
    test.Session.OnPrepareForSleep(false);
    CHECK_EQ(0, test.Wakes);
    CHECK_EQ(0, test.Asked);
    CHECK(test.IsLockHeld());
    test.Session.OnPrepareForSleep(true);
    test.Session.OnPrepareForSleep(true);
    CHECK_EQ(1, test.Sleeps);
}

TEST(SleepWatch, aLockThatComesDuringTheSleepIsLetGo)
{
    TestSession test;
    test.Session.OnPrepareForSleep(true);
    test.GiveLock();
    CHECK(!test.IsLockHeld());
    test.Session.OnPrepareForSleep(false);
    CHECK_EQ(1, test.Asked);
    test.GiveLock();
    CHECK(test.IsLockHeld());
}

TEST(SleepWatch, aGameThatIsntReadyHoldsTheSleepUpForTwoSecondsAtMost)
{
    TestSession test;
    test.IsReady = false;
    test.GiveLock();
    auto start = std::chrono::steady_clock::now();
    test.Session.OnPrepareForSleep(true);
    auto held = std::chrono::steady_clock::now() - start;
    CHECK(!test.IsLockHeld());
    CHECK(held >= std::chrono::milliseconds(2000) && held < std::chrono::milliseconds(2500));
}

TEST(SleepWatch, logindLeavingDuringASleepCountsAsTheWake)
{
    TestSession test;
    test.Session.OnPrepareForSleep(true);
    test.Session.OnLogind(false);
    CHECK_EQ(1, test.Wakes);
    CHECK_EQ(0, test.Asked);
    test.Session.OnLogind(true);
    CHECK_EQ(1, test.Wakes);
    CHECK_EQ(1, test.Asked);
}

TEST(SleepHold, aRunningGameStopsAndGoesOnOnceThePictureMoves)
{
    SleepHold hold;
    CHECK(hold.OnSleep(0) == Step::Mute);
    CHECK(hold.OnPass(false, false, 0) == Step::Hold);
    CHECK(hold.OnPass(false, false, 10) == Step::None);
    CHECK(hold.OnWake(false, 1000) == Step::None);
    CHECK(hold.WantsPresents());
    // a compositor that shows nothing takes one at once, then a second each
    hold.OnPresent(2);
    hold.OnPresent(1000);
    CHECK(hold.OnPass(false, false, 2000) == Step::None);
    for (int i = 0; i < SleepHold::SMOOTH_PRESENTS; i++)
        hold.OnPresent(8);
    CHECK(hold.OnPass(false, false, 2040) == Step::Resume);
    CHECK(!hold.WantsPresents());
    CHECK(hold.OnPass(false, false, 2050) == Step::None);
}

TEST(SleepHold, thePictureIsWaitedForFiveSecondsAtMost)
{
    SleepHold hold;
    hold.OnSleep(0);
    hold.OnPass(false, false, 0);
    hold.OnWake(false, 1000);
    CHECK(hold.OnPass(false, false, 5999) == Step::None);
    CHECK(hold.OnPass(false, false, 6000) == Step::Resume);
}

TEST(SleepHold, aGameThePlayerPausedStaysPaused)
{
    SleepHold hold;
    hold.OnSleep(0);
    CHECK(hold.OnPass(false, true, 0) == Step::Hold);
    CHECK(hold.OnWake(true, 1000) == Step::Release);
    CHECK(hold.OnWake(true, 1001) == Step::None);

    // a menu opened while the picture is waited for
    SleepHold later;
    later.OnSleep(0);
    later.OnPass(false, false, 0);
    later.OnWake(false, 1000);
    CHECK(later.OnPass(false, true, 1010) == Step::Release);
}

TEST(SleepHold, aMenuClosedAfterTheAnnouncementLeavesNoGamePaused)
{
    SleepHold hold;
    hold.OnSleep(0);
    CHECK(hold.OnPass(true, true, 0) == Step::None);
    CHECK(hold.OnPass(false, false, 500) == Step::Hold);
    hold.OnWake(false, 1000);
    CHECK(hold.OnPass(false, false, 6000) == Step::Resume);
}

TEST(SleepHold, aSaveStillBeingWrittenLetsTheGameRunOnForAWhile)
{
    SleepHold hold;
    CHECK(hold.OnSleep(0) == Step::Mute);
    CHECK(hold.OnPass(true, false, 0) == Step::None);
    CHECK(hold.OnPass(true, false, 1000) == Step::None);
    CHECK(hold.OnPass(false, false, 1200) == Step::Hold);

    SleepHold endless;
    endless.OnSleep(0);
    CHECK(endless.OnPass(true, false, SleepHold::MAX_SAVE_WAIT_MS - 1) == Step::None);
    CHECK(endless.OnPass(true, false, SleepHold::MAX_SAVE_WAIT_MS) == Step::Hold);
}

TEST(SleepHold, aSleepCalledOffDuringASaveGoesOnAtOnce)
{
    SleepHold hold;
    hold.OnSleep(0);
    hold.OnPass(true, false, 0);
    CHECK(hold.OnWake(false, 300) == Step::Resume);
}

TEST(SleepHold, asleepAgainBeforeThePictureMovesItIsStillHeld)
{
    SleepHold hold;
    hold.OnSleep(0);
    hold.OnPass(false, false, 0);
    hold.OnWake(false, 1000);
    CHECK(hold.OnSleep(1100) == Step::Hold);
    CHECK(!hold.WantsPresents());
    CHECK(hold.OnPass(true, false, 9000) == Step::None);
    hold.OnWake(false, 10000);
    CHECK(hold.OnPass(false, false, 15000) == Step::Resume);
}

}
