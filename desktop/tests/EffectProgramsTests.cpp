// EffectProgramsTest.kt, case for case, and what only the desktop has: the builds the Lua effects' programs start, without GL
#include "Test.h"
#include "render/EffectPrograms.h"

using namespace Frontend;

namespace
{

struct Fixture
{
    int Builds = 0;
    std::vector<std::shared_ptr<BackgroundTask>> Started;
    EffectPrograms Programs {[this](ProgramSet)
        {
            Builds++;
            return std::make_unique<ProgramList>();
        },
        [this](std::shared_ptr<BackgroundTask> build) { Started.push_back(std::move(build)); }};
};

}

TEST(EffectProgramsTest, askingAgainStartsNoOtherBuild)
{
    Fixture fixture;
    for (int i = 0; i < 3; i++)
        CHECK(fixture.Programs.Ask(ProgramSet::Sun) == BuildState::Pending);
    CHECK(fixture.Programs.Get(ProgramSet::Sun) == nullptr);
    CHECK_EQ(1, (int)fixture.Started.size());
    fixture.Programs.Ask(ProgramSet::Shade);
    CHECK_EQ(2, (int)fixture.Started.size());
}

TEST(EffectProgramsTest, onlyWhatWasAskedForIsPending)
{
    Fixture fixture;
    CHECK(!fixture.Programs.IsReady(ProgramSet::Sun));
    CHECK(fixture.Started.empty());
    CHECK(!fixture.Programs.IsPending);
    fixture.Programs.Ask(ProgramSet::Sun);
    CHECK(fixture.Programs.IsPending);
    fixture.Programs.IsPending = false;
    // Not wanted anymore, so the frame is whole without it
    fixture.Programs.IsReady(ProgramSet::Sun);
    CHECK(!fixture.Programs.IsPending);
}

TEST(EffectProgramsTest, deletingDropsTheBuildsThatWait)
{
    Fixture fixture;
    fixture.Programs.Ask(ProgramSet::Sun);
    fixture.Programs.Delete();
    fixture.Started[0]->Run();
    CHECK_EQ(0, fixture.Builds);
}

TEST(EffectProgramsTest, aRefusedBuildIsReadyInTheSameFrame)
{
    int builds = 0;
    EffectPrograms programs([&](ProgramSet) { return ++builds, std::make_unique<ProgramList>(); }, [](std::shared_ptr<BackgroundTask> build) { build->Refuse(); });
    CHECK(programs.Get(ProgramSet::Sun) != nullptr);
    CHECK(!programs.IsPending);
    CHECK_EQ(1, builds);
    CHECK_EQ(1, programs.FinishedBuilds());
}
