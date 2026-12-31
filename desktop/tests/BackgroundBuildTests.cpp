// BackgroundBuildTest.kt, case for case: a result is taken or deleted exactly once, whenever its owner lets go of it
#include <future>
#include <thread>

#include "Test.h"
#include "render/BackgroundBuild.h"

using namespace Frontend;

namespace
{

int builds = 0, deletions = 0;
std::thread::id deleter;

struct Program
{
    ~Program()
    {
        deletions++;
        deleter = std::this_thread::get_id();
    }
};

BackgroundBuild<Program> NewBuild(bool works = true)
{
    builds = deletions = 0;
    return BackgroundBuild<Program>([works]
    {
        builds++;
        return works ? std::make_unique<Program>() : nullptr;
    });
}

}

TEST(BackgroundBuildTest, theOwnerTakesTheResult)
{
    BackgroundBuild<Program> build = NewBuild();
    CHECK(!build.IsFinished());
    build.Run();
    CHECK(build.IsFinished());
    std::unique_ptr<Program> program = build.Take();
    CHECK(program != nullptr);
    build.Drop();
    CHECK_EQ(0, deletions);
}

TEST(BackgroundBuildTest, aFailureIsAResultToo)
{
    BackgroundBuild<Program> build = NewBuild(false);
    build.Run();
    CHECK(build.IsFinished());
    CHECK(build.Take() == nullptr);
}

TEST(BackgroundBuildTest, aRefusedBuildRunsAtTheOwners)
{
    BackgroundBuild<Program> build = NewBuild();
    build.Refuse();
    CHECK_EQ(0, builds);
    build.Wait();
    CHECK(build.IsFinished());
    CHECK(build.Take() != nullptr);
    CHECK_EQ(1, builds);
}

TEST(BackgroundBuildTest, aBuildDroppedBeforeItRunsBuildsNothing)
{
    BackgroundBuild<Program> build = NewBuild();
    build.Drop();
    build.Run();
    build.Refuse();
    CHECK(!build.IsFinished());
    CHECK_EQ(0, builds);
}

TEST(BackgroundBuildTest, aFinishedBuildThatIsDroppedIsDeleted)
{
    BackgroundBuild<Program> build = NewBuild();
    build.Run();
    build.Drop();
    CHECK_EQ(1, deletions);
}

TEST(BackgroundBuildTest, aBuildDroppedWhileItRunsIsDeletedOnItsThread)
{
    deletions = 0;
    std::promise<void> hasStarted, mayFinish;
    BackgroundBuild<Program> build([&]
    {
        hasStarted.set_value();
        mayFinish.get_future().wait();
        return std::make_unique<Program>();
    });
    std::thread worker([&] { build.Run(); });
    const std::thread::id workerId = worker.get_id();
    hasStarted.get_future().wait();
    // Returns while the build still runs
    build.Drop();
    mayFinish.set_value();
    worker.join();
    CHECK_EQ(1, deletions);
    CHECK(deleter == workerId);
    CHECK(build.Take() == nullptr);
}

TEST(BackgroundBuildTest, aWaitEndsWithTheBuild)
{
    BackgroundBuild<Program> build = NewBuild();
    std::thread worker([&] { build.Run(); });
    build.Wait();
    const bool isFinished = build.IsFinished();
    worker.join();
    CHECK(isFinished);
}
