// DebandFoldTest.kt, case for case, without the filter table's and those with several surfaces: the Fold inner screen at 8x, a 3408 x 3088 frame texture shown in about 4.5 Mpx of screens
#include "Test.h"
#include "render/DebandFold.h"
#include "render/PassRegions.h"

using namespace Frontend;

namespace
{

const long long FRAME_TEXELS = 3408LL * 3088, DRAWN_PIXELS = 4500000;

// what the deband pass would draw of the bottom screen of a [scale] times bigger frame with a 342 wide view
long long BottomTexels(int scale, bool isBottomScreenWide)
{
    FrameView frame;
    frame.TopWidth = 342;
    frame.Width = frame.TopWidth * scale;
    frame.Height = frame.FrameHeight() * scale;
    PassRegions regions;
    regions.Update(frame, frame.Width, frame.Height, isBottomScreenWide, false, 0, 0);
    return regions.FilterBottom.Texels();
}

}

TEST(DebandFold, foldsWhenEverythingAllowsIt)
{
    CHECK(ShouldFoldDeband(true, true, DRAWN_PIXELS, FRAME_TEXELS));
}

TEST(DebandFold, switchOffKeepsThePrePass)
{
    CHECK(!ShouldFoldDeband(false, true, DRAWN_PIXELS, FRAME_TEXELS));
}

TEST(DebandFold, aFilterThatCantTakeItKeepsThePrePass)
{
    CHECK(!ShouldFoldDeband(true, false, DRAWN_PIXELS, FRAME_TEXELS));
}

TEST(DebandFold, screensDrawingAsManyPixelsAsTheFrameHasTexelsKeepThePrePass)
{
    CHECK(!ShouldFoldDeband(true, true, FRAME_TEXELS, FRAME_TEXELS));
}

TEST(DebandFold, anUpscaledFrameKeepsThePrePass)
{
    // 1x frame (256x390) on a 1080x2400 phone's two screens
    CHECK(!ShouldFoldDeband(true, true, 1440000, 256 * 390));
}

TEST(DebandFold, oneFewerPixelThanTexelsFolds)
{
    CHECK(ShouldFoldDeband(true, true, FRAME_TEXELS - 1, FRAME_TEXELS));
}

TEST(DebandFold, nothingDrawnKeepsThePrePass)
{
    CHECK(!ShouldFoldDeband(true, true, 0, FRAME_TEXELS));
}

TEST(DebandFold, withLuaEffectsTheBottomScreenGoesByItsOwnPartOfThePass)
{
    // 640x480 of bottom screen: 1028x770 texels at 4x, 516x386 at 2x
    CHECK(LeavesBottomDeband(true, 640 * 480, BottomTexels(4, false)));
    CHECK(!LeavesBottomDeband(true, 640 * 480, BottomTexels(2, false)));
    // as the wide screen all 342 columns are drawn
    CHECK(!LeavesBottomDeband(true, 1280 * 720, BottomTexels(4, false)));
    CHECK(LeavesBottomDeband(true, 1280 * 720, BottomTexels(4, true)));
}

TEST(DebandFold, aBottomScreenThatDoesntFoldWithoutTheEffectKeepsThePass)
{
    CHECK(!LeavesBottomDeband(false, 640 * 480, BottomTexels(4, false)));
}

TEST(DebandFold, aWindowWithoutTheBottomScreenLeavesNothing)
{
    CHECK(!LeavesBottomDeband(true, 0, BottomTexels(4, false)));
}
