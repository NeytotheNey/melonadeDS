// The play time clock with a time of its own (the app's PlayTimeTrackerTest.kt)
#include "Test.h"

#include "PlayTime.h"

using Frontend::PlayTimeTracker;

namespace Tests
{

namespace
{

constexpr int64_t SECOND = 1000;

struct Fixture
{
    int64_t Now = 5000;
    std::vector<std::pair<std::string, int64_t>> Saved;
    PlayTimeTracker Tracker {[this] { return Now; }, [this](const std::string& path, int64_t ms) { Saved.emplace_back(path, ms); }};

    // [seconds] of the main loop, with a pass every tenth of a second
    void Run(bool isRunning, int seconds)
    {
        for (int i = 0; i < seconds * 10; i++)
        {
            Tracker.Update(isRunning);
            Now += SECOND / 10;
        }
        Tracker.Update(isRunning);
    }
    using List = std::vector<std::pair<std::string, int64_t>>;
};

}

TEST(PlayTime, aStopSavesTheTimeSinceTheStart)
{
    Fixture f;
    f.Tracker.Start("a");
    f.Now += 10 * SECOND;
    f.Tracker.Stop();
    CHECK((f.Saved == Fixture::List {{"a", 10 * SECOND}}));
}

TEST(PlayTime, aLongPartIsSavedAtThePauseAndThePausedTimeDoesNotCount)
{
    Fixture f;
    f.Tracker.Start("a");
    f.Run(true, 30);
    CHECK(f.Saved.empty());
    f.Run(false, 100);
    CHECK((f.Saved == Fixture::List {{"a", 30 * SECOND}}));
    f.Run(true, 5);
    f.Tracker.Stop();
    CHECK((f.Saved == Fixture::List {{"a", 30 * SECOND}, {"a", 5 * SECOND}}));
}

TEST(PlayTime, shortPartsAddUpAndAreSavedOnceTogether)
{
    Fixture f;
    f.Tracker.Start("a");
    for (int i = 0; i < 2; i++)
    {
        f.Run(true, 10);
        f.Run(false, 40);
    }
    CHECK(f.Saved.empty());
    f.Run(true, 10);
    f.Run(false, 40);
    CHECK((f.Saved == Fixture::List {{"a", 30 * SECOND}}));
}

TEST(PlayTime, aLongGameIsSavedEveryFiveMinutes)
{
    Fixture f;
    f.Tracker.Start("a");
    f.Run(true, 299);
    CHECK(f.Saved.empty());
    f.Run(true, 1);
    CHECK((f.Saved == Fixture::List {{"a", 300 * SECOND}}));
    f.Run(true, 301);
    CHECK((f.Saved == Fixture::List {{"a", 300 * SECOND}, {"a", 300 * SECOND}}));
    f.Tracker.Stop();
    CHECK((f.Saved.back() == std::pair<std::string, int64_t>("a", SECOND)));
}

TEST(PlayTime, aShortPartIsSavedDuringALongPauseOnce)
{
    Fixture f;
    f.Tracker.Start("a");
    f.Run(true, 10);
    f.Run(false, 1000);
    f.Tracker.Stop();
    CHECK((f.Saved == Fixture::List {{"a", 10 * SECOND}}));
}

TEST(PlayTime, nothingCountsWithoutAGame)
{
    Fixture f;
    f.Run(true, 400);
    f.Tracker.Start("a");
    f.Now += 10 * SECOND;
    f.Tracker.Stop();
    f.Tracker.Stop();
    f.Run(true, 400);
    f.Tracker.Start("b");
    f.Now += 5 * SECOND;
    f.Tracker.Stop();
    CHECK((f.Saved == Fixture::List {{"a", 10 * SECOND}, {"b", 5 * SECOND}}));
}

TEST(PlayTime, theClockGoesForward)
{
    int64_t first = Frontend::AwakeNowMs();
    CHECK(first > 0);
    CHECK(Frontend::AwakeNowMs() >= first);
}

}
