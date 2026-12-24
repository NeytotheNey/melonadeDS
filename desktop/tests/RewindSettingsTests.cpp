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

TEST(RewindSettings, theMemoryTextWarnsOverAFifthOfTheMemory)
{
    constexpr uint64_t GB = 1024ull * 1024 * 1024;
    CHECK(RewindMemoryText(10, 15, 16 * GB) == "Max. memory usage in DS games: 120 MB (DSi games use about 2.5 times more)");
    CHECK(RewindMemoryText(1, 90, 64 * GB) == "Max. memory usage in DS games: 7.03 GB (DSi games use about 2.5 times more)");
    CHECK(RewindMemoryText(1, 90, 16 * GB).find("above recommended limit") != std::string::npos);
    CHECK(RewindMemoryText(1, 90, 0).find("above recommended limit") == std::string::npos);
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
