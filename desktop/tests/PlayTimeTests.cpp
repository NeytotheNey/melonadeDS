// The play time clock with a time of its own (the app's PlayTimeTrackerTest.kt)
#include <atomic>
#include <chrono>
#include <future>
#include <map>
#include <thread>

#include "PlayTime.h"
#include "Test.h"

using Frontend::PlayTimeStore;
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

TEST(PlayTimeStore, addingDoesntWaitForAWrite)
{
    std::promise<void> goOn;
    std::shared_future<void> answer = goOn.get_future().share();
    Fixture::List written;
    bool stored;
    {
        PlayTimeStore store([&](const std::string& path, int64_t ms) { answer.wait(); written.emplace_back(path, ms); return true; });
        store.Add("a", 1);
        store.Add("b", 2);
        goOn.set_value();
        stored = store.Close(std::chrono::seconds(2));
    }
    CHECK(stored);
    CHECK((written == Fixture::List {{"a", 1}, {"b", 2}}));
}

TEST(PlayTimeStore, whatFailsIsKeptForItsGameAndStoredOnce)
{
    std::atomic<bool> isLocked = true;
    std::atomic<int> tries = 0;
    std::map<std::string, int64_t> total;
    bool stored;
    {
        PlayTimeStore store([&](const std::string& path, int64_t ms)
        {
            tries++;
            if (isLocked)
                return false;
            total[path] += ms;
            return true;
        }, std::chrono::milliseconds(1));
        store.Add("a", 100);
        while (tries < 3)
            std::this_thread::yield();
        store.Add("b", 5);
        store.Add("a", 20);
        isLocked = false;
        stored = store.Close(std::chrono::seconds(2));
    }
    CHECK(stored);
    CHECK((total == std::map<std::string, int64_t> {{"a", 120}, {"b", 5}}));
}

TEST(PlayTimeStore, theLimitRunsFromTheFirstWordOfClosing)
{
    std::atomic<bool> isLocked = true;
    std::atomic<int> stored = 0;
    PlayTimeStore store([&](const std::string&, int64_t) { return !isLocked && ++stored > 0; }, std::chrono::hours(1));
    store.Add("a", 1);
    store.BeginClose(std::chrono::seconds(20));
    // written while the UI thread still waits for something else, and a later limit doesn't cut it short
    isLocked = false;
    CHECK(store.Close(std::chrono::milliseconds(0)));
    CHECK(stored == 1);

    PlayTimeStore stuck([](const std::string&, int64_t) { return false; }, std::chrono::hours(1));
    stuck.Add("a", 1);
    stuck.BeginClose(std::chrono::milliseconds(0));
    auto start = std::chrono::steady_clock::now();
    CHECK(!stuck.Close(std::chrono::seconds(20)));
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
}

TEST(PlayTimeStore, aCloseTriesUntilItsLimit)
{
    auto closeTime = [](int failures, int limitMs, bool& stored)
    {
        std::atomic<int> left = failures;
        PlayTimeStore store([&](const std::string&, int64_t) { return left-- <= 0; }, std::chrono::hours(1));
        store.Add("a", 1);
        auto start = std::chrono::steady_clock::now();
        stored = store.Close(std::chrono::milliseconds(limitMs));
        return std::chrono::steady_clock::now() - start;
    };
    bool stored = false, lost = true;
    auto unlocked = closeTime(3, 5000, stored), locked = closeTime(1 << 30, 60, lost);
    CHECK(stored && unlocked < std::chrono::seconds(4));
    CHECK(!lost);
    CHECK(locked >= std::chrono::milliseconds(60) && locked < std::chrono::seconds(2));
}

}
