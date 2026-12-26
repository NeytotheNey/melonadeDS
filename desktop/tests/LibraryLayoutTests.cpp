// The library's sizes, strip and scroll (the app's LibraryLayoutTest and LibraryScrollTest)
#include "Test.h"

#include "ui/LibraryLayout.h"

using namespace Ui;

TEST(LibraryLayout, theDesignsHaveTheirOwnSizes)
{
    LibrarySizes wide = MakeLibrarySizes(1280, 720);
    CHECK(wide.IsWide);
    CHECK_NEAR(380.f, wide.Side, 0.5f);
    CHECK_NEAR(102.f, wide.Strip, 0.f);
    CHECK_NEAR(172.f, wide.Play, 0.f);
    CHECK(!wide.HasLowSide);
    LibrarySizes tall = MakeLibrarySizes(412, 915);
    CHECK(!tall.IsWide);
    CHECK_NEAR(74.f, tall.Strip, 0.f);
    CHECK_NEAR(235.f, tall.Info, 1.f);
    CHECK_NEAR(112.f, tall.Play, 1.f);
}

TEST(LibraryLayout, aNarrowPanelInAHighWindowHasALowerPlay)
{
    LibrarySizes unfolded = MakeLibrarySizes(852, 808);
    CHECK_NEAR(126.5f, unfolded.Play, 0.1f);
    CHECK(!unfolded.HasLowSide);
}

TEST(LibraryLayout, inALowWindowTheHeightLimitsPlay)
{
    for (auto [width, height] : {std::pair(970, 419), std::pair(915, 388), std::pair(1140, 497)})
    {
        LibrarySizes sizes = MakeLibrarySizes((float)width, (float)height);
        CHECK_NEAR(height * 0.239f, sizes.Play, 0.1f);
        CHECK(sizes.HasLowSide);
    }
    CHECK_NEAR(80.f, MakeLibrarySizes(640, 320).Play, 0.f);
}

TEST(LibraryLayout, aSmallSquareWindowPutsTheDetailsBelow)
{
    CHECK(!MakeLibrarySizes(427, 320).IsWide);
    CHECK(!MakeLibrarySizes(768, 884).IsWide);
    CHECK(MakeLibrarySizes(640, 480).IsWide);
}

TEST(LibraryLayout, onlyAWindowLikeAPhoneHeldSidewaysIsLow)
{
    for (auto [width, height] : {std::pair(970, 443), std::pair(640, 360), std::pair(1140, 521)})
        CHECK(IsLowWindow((float)width, (float)height));
    for (auto [width, height] : {std::pair(443, 970), std::pair(1280, 720), std::pair(960, 600), std::pair(427, 320)})
        CHECK(!IsLowWindow((float)width, (float)height));
}

TEST(LibraryLayout, theNameMakesRoomForTheButtons)
{
    ControlPlan wide = PlanControls(880, 170, 20, 330, false);
    CHECK_NEAR(170.f, wide.Name, 0.f);
    CHECK_NEAR(330.f, wide.Row, 0.f);
    // a tall window's buttons take all the room beside the name
    CHECK_NEAR(260.f, PlanControls(400, 140, 12, 0, false).Row, 0.f);
    // the name gets narrower, then goes
    CHECK_NEAR(106.f, PlanControls(300, 140, 12, 0, false).Name, 0.f);
    ControlPlan narrow = PlanControls(240, 140, 12, 0, false);
    CHECK_NEAR(0.f, narrow.Name, 0.f);
    CHECK_NEAR(228.f, narrow.Row, 0.f);
    // in a low window they lie over it
    CHECK_NEAR(140.f, PlanControls(300, 140, 20, LIBRARY_BUTTONS_WIDTH, true).Name, 0.f);
    CHECK_NEAR(0.f, PlanControls(-8, 0, 20, 330, false).Row, 0.f);
}

TEST(LibraryLayout, aStripsShownChipIsWider)
{
    StripPlaces few = MakeStripPlaces(908, 10, 2, true, 56, 96, 66, 8);
    CHECK_NEAR(90.f, few.Chip, 0.f);
    CHECK_NEAR(908.f, few.Total(), 0.01f);
    CHECK_NEAR(180.f, few.Left(2), 0.f);
    CHECK_NEAR(98.f, few.Width(2), 0.f);
    CHECK_NEAR(278.f, few.Left(3), 0.f);
    CHECK_NEAR(90.f, few.Width(3), 0.f);
    CHECK_NEAR(56.f, MakeStripPlaces(900, 5000, 0, true, 56, 96, 66, 8).Chip, 0.f);
    CHECK_NEAR(96.f, MakeStripPlaces(900, 1, 0, true, 56, 96, 66, 8).Chip, 0.f);
    StripPlaces tall = MakeStripPlaces(480, 5000, 7, false, 56, 96, 66, 8);
    CHECK_NEAR(74.f, tall.Width(7), 0.f);
    CHECK_NEAR(8 * 66.f + 8, tall.Left(8), 0.f);
}

TEST(LibraryLayout, aStripStartsAtTheFirstChipInSight)
{
    StripPlaces strip = MakeStripPlaces(560, 5000, 3, true, 56, 96, 66, 8);
    for (float scroll : {0.f, 55.f, 56.f, 170.f, 231.f, 232.f, 100000.f})
    {
        int first = strip.First(scroll);
        CHECK(strip.Left(first) + strip.Width(first) > scroll);
        CHECK(first == 0 || strip.Left(first - 1) + strip.Width(first - 1) <= scroll);
    }
    CHECK_EQ(4999, strip.First(1e9f));
}

TEST(LibraryLayout, aScrollGoesNoFurtherThanItTakes)
{
    CHECK_NEAR(0.f, ScrollToWhole(0, 100, 50, 300, 1000, 50), 0.f);
    CHECK_NEAR(50.f, ScrollToWhole(0, 250, 50, 300, 1000, 50), 0.f);
    CHECK_NEAR(150.f, ScrollToWhole(400, 200, 50, 300, 1000, 50), 0.f);
    CHECK_NEAR(0.f, ScrollToWhole(400, 0, 50, 300, 1000, 50), 0.f);
    CHECK_NEAR(700.f, ScrollToWhole(0, 950, 50, 300, 1000, 50), 0.f);
    CHECK_NEAR(0.f, ScrollToWhole(20, 50, 50, 300, 200, 50), 0.f);
}

TEST(LibraryLayout, theLastFactsGoWhenThereIsNoRoom)
{
    CHECK_EQ(3, FittingCount({8, 17, 17}, 12, 66));
    CHECK_EQ(2, FittingCount({8, 17, 17}, 12, 65));
    CHECK_EQ(0, FittingCount({8, 17, 17}, 12, 7));
}

TEST(LibraryLayout, capitalsOfThePixelFontTakeWholeFontPixels)
{
    float fontPixel = 75 / 1400.f;
    WordFit fit = FitWord(158, 10 * fontPixel, 0);
    CHECK(fit.IsPixelFont);
    CHECK_NEAR(15 * 1400 / 75.f, fit.Em, 0.01f);
    CHECK_NEAR(150.f, fit.Baseline, 0.01f);
    // the letters of the pixel font always touch the edge
    CHECK_NEAR(0.f, fit.LeftShift(11 * fontPixel), 0.f);
}

TEST(LibraryLayout, lettersOfAnotherFontFitWholeIntoTheColumn)
{
    WordFit fit = FitWord(100, 0.9f, 0.1f);
    CHECK(!fit.IsPixelFont);
    CHECK_NEAR(100.f, fit.Em, 0.01f);
    CHECK_NEAR(90.f, fit.Baseline, 0.01f);
    CHECK_NEAR(5.f, fit.LeftShift(0.95f), 0.01f);
}
