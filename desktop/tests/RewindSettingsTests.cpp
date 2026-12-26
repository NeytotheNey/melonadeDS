#include "RewindSettings.h"
#include "Test.h"

using namespace Frontend;

TEST(RewindSettings, storedValuesAreCutToWhatTheSettingsOffer)
{
    RewindSettings rewind = MakeRewindSettings(true, 10, 15);
    CHECK(rewind.IsEnabled);
    CHECK_EQ(10, rewind.PeriodSeconds);
    CHECK_EQ(150, rewind.LengthSeconds);
    rewind = MakeRewindSettings(true, 0, 0);
    CHECK_EQ(1, rewind.PeriodSeconds);
    CHECK_EQ(10, rewind.LengthSeconds);
    rewind = MakeRewindSettings(true, 1000, 1000000000);
    CHECK_EQ(60, rewind.PeriodSeconds);
    CHECK_EQ(900, rewind.LengthSeconds);
}

TEST(RewindSettings, theDefaultLengthFollowsTheMemory)
{
    CHECK_EQ(7, DefaultRewindSteps(6'000'000'000ull));
    CHECK_EQ(15, DefaultRewindSteps(6'500'000'000ull));
    CHECK_EQ(15, DefaultRewindSteps(16'000'000'000ull));
}

namespace
{

constexpr uint64_t GB = 1024ull * 1024 * 1024;

int Count(int period, int steps, bool isDsi, const RewindMemory& memory)
{
    return RewindStateCount(MakeRewindSettings(true, period, steps), {isDsi, false}, memory);
}

}

TEST(RewindSettings, theStatesTakeAQuarterOfTheMemoryAtMost)
{
    // the defaults fit
    CHECK_EQ(15, Count(10, 15, false, {16 * GB, false}));
    CHECK_EQ(15, Count(10, 15, true, {16 * GB, true}));
    // 4 GB for 900 states of 9 or 21 MB, and Windows counts whole buffers
    CHECK_EQ(455, Count(1, 90, false, {16 * GB, false}));
    CHECK_EQ(195, Count(1, 90, true, {16 * GB, false}));
    CHECK_EQ(195, Count(1, 90, false, {16 * GB, true}));
    CHECK_EQ(900, Count(1, 90, true, {128 * GB, true}));
    // unknown counts as 4 GB
    CHECK_EQ(113, Count(1, 90, false, {0, false}));
    CHECK_EQ(1, Count(1, 90, true, {GB / 100, false}));
}

TEST(RewindSettings, theMemoryExpansionIsInEveryState)
{
    RewindSettings longest = MakeRewindSettings(true, 1, 90);
    CHECK_EQ(240, RewindStateCount(longest, {false, true}, {16 * GB, false}));
    // Windows counts the whole buffer, which it fits in
    CHECK_EQ(195, RewindStateCount(longest, {false, true}, {16 * GB, true}));
    CHECK_EQ(15, RewindStateCount(MakeRewindSettings(true, 10, 15), {false, true}, {16 * GB, false}));
}

TEST(RewindSettings, aGbaGamesStatesAreSmall)
{
    RewindSettings longest = MakeRewindSettings(true, 1, 90);
    CHECK_EQ(900, RewindStateCount(longest, {.IsGba = true}, {16 * GB, false}));
    // 5 MB each where a whole buffer counts
    CHECK_EQ(819, RewindStateCount(longest, {.IsGba = true}, {16 * GB, true}));
}

TEST(RewindSettings, atLeastOneStateIsKept)
{
    CHECK_EQ(1, Count(60, 1, false, {16 * GB, false}));
    CHECK_EQ(1, Count(10, 1, false, {16 * GB, false}));
    CHECK_EQ(3, Count(40, 15, false, {16 * GB, false}));
}

TEST(RewindSettings, theMemoryTextSaysHowFarBackItGoes)
{
    CHECK(RewindMemoryText(MakeRewindSettings(true, 10, 15), {16 * GB, false}) == "Max. memory usage: 135 MB in most DS games, 315 MB in DSi games");
    CHECK(RewindMemoryText(MakeRewindSettings(true, 1, 90), {16 * GB, false}) == "Max. memory usage: 4.00 GB in most DS games, 4.00 GB in DSi games\n"
        "Memory usage above recommended limit\n"
        "States get at most a quarter of this computer's memory: DS games go back up to 455s, DSi games up to 195s");
    CHECK(RewindMemoryText(MakeRewindSettings(true, 60, 1), {16 * GB, false}) == "Max. memory usage: 9 MB in most DS games, 21 MB in DSi games\n"
        "The length is shorter than the save period, so the last state is kept, up to 60s back");
}

TEST(RewindSettings, timesReadAsInTheApp)
{
    CHECK(RewindTimeText(600, 600) == "0s");
    CHECK(RewindTimeText(1200, 600) == "10s");
    CHECK(RewindTimeText(1230, 600) == "10.5s");
    CHECK(RewindTimeText(1205, 600) == "10.08s");
    CHECK(RewindTimeText(3600, 0) == "1m0s");
    CHECK(RewindTimeText(9476, 0) == "2m37.93s");
    CHECK(RewindTimeText(0, 600) == "0s");
}

TEST(RewindSettings, theRowIsCenteredUntilItScrolls)
{
    RewindRow row = PlaceRewindRow(3, 100, 500);
    CHECK_NEAR(100, row.Left, 0.01f);
    CHECK_NEAR(0, row.Most, 0.01f);
    row = PlaceRewindRow(10, 100, 500);
    CHECK_NEAR(0, row.Left, 0.01f);
    CHECK_NEAR(500, row.Most, 0.01f);
    CHECK_NEAR(0, RewindScrollTo(0, 100, 500, row.Most), 0.01f);
    CHECK_NEAR(200, RewindScrollTo(4, 100, 500, row.Most), 0.01f);
    CHECK_NEAR(500, RewindScrollTo(9, 100, 500, row.Most), 0.01f);
}
