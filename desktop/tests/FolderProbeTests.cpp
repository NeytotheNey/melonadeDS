// Threads in folders that may never answer (src/FolderProbe.h), and the watch of a folder (src/SaveKeeper.h)
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "FolderProbe.h"
#include "SaveKeeper.h"
#include "SaveTree.h"
#include "Test.h"

using namespace Frontend;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

FolderProbe::Job Answer(const std::string& folder, int value)
{
    return {folder, [value]() -> std::any { return value; }};
}

bool WaitFor(const std::function<bool()>& isDone)
{
    for (int i = 0; i < 1000 && !isDone(); i++)
        std::this_thread::sleep_for(5ms);
    return isDone();
}

}

TEST(FolderProbe, theAnswersComeInTheJobsOrder)
{
    FolderProbe probe;
    std::vector<std::any> answers = probe.Run({Answer("a", 1), Answer("b", 2), Answer("a", 3)}, 5000ms);
    CHECK(answers.size() == 3);
    for (int i = 0; i < 3; i++)
        CHECK(std::any_cast<int>(answers[i]) == i + 1);
    CHECK(WaitFor([&] { return probe.RunningThreads() == 0; }));
}

TEST(FolderProbe, oneThatHangsHoldsNothingUpAndGetsNoSecondThread)
{
    std::promise<void> release;
    std::shared_future<void> released = release.get_future().share();
    auto started = std::make_shared<std::atomic<int>>(0);
    FolderProbe::Job dead {"dead", [released, started]() -> std::any
    {
        ++*started;
        released.wait();
        return 9;
    }};
    auto probe = std::make_unique<FolderProbe>();
    for (int start = 0; start < 5; start++)
    {
        auto begin = std::chrono::steady_clock::now();
        std::vector<std::any> answers = probe->Run({dead, Answer("alive", start)}, 60ms);
        CHECK(std::chrono::steady_clock::now() - begin < 2000ms);
        CHECK(!answers[0].has_value() && std::any_cast<int>(answers[1]) == start);
        CHECK(!probe->Start(dead).has_value());
    }
    CHECK(*started == 1 && probe->RunningThreads() == 1);
    // the thread outlives the probe and everything of it
    FolderProbe copy = *probe;
    probe.reset();
    release.set_value();
    CHECK(WaitFor([&] { return copy.RunningThreads() == 0; }));
    CHECK(std::any_cast<int>(copy.Run({Answer("dead", 4)}, 5000ms)[0]) == 4);
}

TEST(FolderProbe, workThatThrowsIsNoAnswer)
{
    FolderProbe probe;
    std::vector<std::any> answers = probe.Run({{"a", []() -> std::any { throw std::runtime_error("no"); }}, Answer("a", 1)}, 5000ms);
    CHECK(!answers[0].has_value() && std::any_cast<int>(answers[1]) == 1);
}

TEST(FolderProbe, itWaitsLongerOnlyForWhatIsNeeded)
{
    auto slow = [](const std::string& folder)
    {
        return FolderProbe::Job {folder, []() -> std::any
        {
            std::this_thread::sleep_for(150ms);
            return 1;
        }};
    };
    FolderProbe probe;
    int slowCalls = 0;
    FolderProbe::Patience patience {20ms, 5000ms, [](const std::vector<std::any>& results) { return !results[0].has_value(); }, [&] { slowCalls++; }, {}};
    CHECK(probe.Run({slow("needed"), Answer("b", 2)}, patience)[0].has_value() && slowCalls == 1);
    CHECK(!probe.Run({Answer("needed", 1), slow("b")}, patience)[1].has_value() && slowCalls == 1);
    // a cancel ends it
    std::promise<void> release;
    std::shared_future<void> released = release.get_future().share();
    patience.IsCancelled = std::make_shared<std::atomic<bool>>(false);
    patience.OnSlow = [&] { *patience.IsCancelled = true; };
    auto begin = std::chrono::steady_clock::now();
    CHECK(!probe.Run({{"dead", [released]() -> std::any { released.wait(); return 1; }}}, patience)[0].has_value());
    CHECK(std::chrono::steady_clock::now() - begin < 2000ms);
    release.set_value();
    CHECK(WaitFor([&] { return probe.RunningThreads() == 0; }));
}

TEST(FolderWatch, itTellsAFolderThatGoesAndOneThatNeverAnswers)
{
    SaveTree tree;
    FolderProbe probe;
    FolderWatch watch;
    int64_t now = 0;
    auto isAwayAfter = [&](int looks)
    {
        for (int look = 0; look < looks; look++)
        {
            now += SaveKeeper::WATCH_MS;
            watch.Update(probe, now);
            (void)WaitFor([&] { return probe.RunningThreads() == 0; });
        }
        return watch.IsAway();
    };
    watch.Begin({tree.Saves, PlaceInFileSystem(tree.Saves)});
    CHECK(!isAwayAfter(3));
    tree.Move(tree.Saves, tree.Root / "away");
    CHECK(isAwayAfter(3));
    tree.Move(tree.Root / "away", tree.Saves);
    CHECK(!isAwayAfter(3));
    // the mount point that stays when the drive goes
    watch.Begin({tree.Saves, "."});
    CHECK(isAwayAfter(3));
    // behind a thread that's stuck in the folder: a minute of silence
    std::promise<void> release;
    std::shared_future<void> released = release.get_future().share();
    CHECK(probe.Start({PathToUtf8(tree.Saves), [released]() -> std::any { released.wait(); return 1; }}).has_value());
    watch.Begin({tree.Saves, ""});
    for (int64_t passed = 0; passed < SaveKeeper::SILENCE_MS; passed += SaveKeeper::WATCH_MS)
    {
        CHECK(!watch.IsAway());
        watch.Update(probe, now += SaveKeeper::WATCH_MS);
    }
    watch.Update(probe, now += SaveKeeper::WATCH_MS);
    CHECK(watch.IsAway());
    release.set_value();
    CHECK(WaitFor([&] { return probe.RunningThreads() == 0; }));
}

}
