// Threads in folders that may never answer (src/FolderProbe.h), and the watch of the running game's save folder (src/SaveWatch.h)
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "FolderProbe.h"
#include "SaveTree.h"
#include "SaveWatch.h"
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

TEST(SaveWatch, aFolderThatGoesAndComesBackIsToldOnce)
{
    SaveTree tree;
    SaveTree::Write(tree.InFolder, "");
    FolderProbe probe;
    SaveWatch watch;
    int64_t now = 0;
    // the events until nothing new came for a few looks
    auto events = [&]
    {
        std::vector<SaveWatch::Event> seen;
        for (int look = 0; look < 6; look++)
        {
            now += SaveWatch::INTERVAL_MS;
            SaveWatch::Event event = watch.Update(probe, now);
            (void)WaitFor([&] { return probe.RunningThreads() == 0; });
            if (event != SaveWatch::Event::None)
                seen.push_back(event);
        }
        return seen;
    };
    using Events = std::vector<SaveWatch::Event>;
    CHECK(events().empty());
    watch.Begin(tree.InFolder, PlaceInFileSystem(tree.Saves), false);
    CHECK(events().empty() && !watch.IsLost());
    SaveTree::Write(tree.InFolder, "data");
    CHECK(events() == Events {SaveWatch::Event::FirstData});
    fs::rename(tree.Saves, tree.Root / "away");
    CHECK(events() == Events {SaveWatch::Event::Lost} && watch.IsLost());
    fs::rename(tree.Root / "away", tree.Saves);
    CHECK(events() == Events {SaveWatch::Event::Back} && !watch.IsLost());
    watch.End();
    CHECK(events().empty());
    // the mount point that stays when the drive goes
    watch.Begin(tree.InFolder, ".", true);
    CHECK(events() == Events {SaveWatch::Event::Lost});
}

}
