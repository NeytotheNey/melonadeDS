// PassRegionsTest.kt, case for case: frames at 4x with a 342 wide view, 1368 x 1544 texels without a guard band
#include "Test.h"
#include "render/PassRegions.h"

using namespace Frontend;
using MelonDSAndroid::FrameGuard;

namespace
{

FrameView WideFrame(const FrameGuard& guard = {}, int offsetX = 0)
{
    FrameView frame;
    frame.Width = 1368;
    frame.Height = 1544;
    frame.TopWidth = 342;
    frame.TopGuard = guard;
    frame.ViewOffsetX = offsetX;
    // with the camera's window, so only the guard band isn't shown
    frame.Window = WideWindow::Centered(342, 342);
    return frame;
}

// 64 more columns and rows on two sides: 1624 x 1800 texels
FrameView GuardedFrame(const FrameGuard& guard = {64, 0, 64, 0}, int offsetX = 0)
{
    FrameView frame = WideFrame(guard, offsetX);
    frame.Width = 1624;
    frame.Height = 1800;
    frame.TopWidth = 406;
    frame.TopMargin = 32;
    return frame;
}

struct Effects
{
    bool IsBottomScreenWide = false, IsTopScreenWhole = false;
    float BlurRadius = 0;
    int FilterPasses = 0;
};

PassRegions Regions(const FrameView& frame, const Effects& effects = {})
{
    PassRegions regions;
    regions.Update(frame, frame.Width, frame.Height, effects.IsBottomScreenWide, effects.IsTopScreenWhole, effects.BlurRadius, effects.FilterPasses);
    return regions;
}

}

// left, top, right and bottom, as IntRect's four values so that a failure shows them
#define CHECK_REGION(left, top, right, bottom, region) \
    do \
    { \
        const PassRegion region_ = (region); \
        CHECK_EQ((IntRect {left, top, right, bottom}), (IntRect {region_.Left, region_.Top, region_.Right, region_.Bottom})); \
    } while (0)

TEST(PassRegions, withoutAGuardTheTopScreenAndTheGapsFirstRowsAreDrawn)
{
    PassRegions regions = Regions(WideFrame());
    CHECK_REGION(0, 0, 1368, 770, regions.Output);
    CHECK_REGION(0, 0, 1368, 770, regions.BlurRows);
    CHECK_REGION(0, 0, 1368, 770, regions.Color);
    CHECK_REGION(0, 0, 1368, 770, regions.FilterTop);
    // the narrow screen's 256 columns from the middle, with 2 texels around them
    CHECK_REGION(170, 774, 1198, 1544, regions.FilterBottom);
}

TEST(PassRegions, aGuardBandIsDrawnOnlyAsFarAsTheBlurReads)
{
    PassRegions regions = Regions(GuardedFrame(), {.BlurRadius = 4});
    CHECK_REGION(254, 254, 1624, 1026, regions.Output);
    CHECK_REGION(254, 237, 1624, 1026, regions.BlurRows);
    CHECK_REGION(237, 237, 1624, 1026, regions.Color);
    CHECK_REGION(426, 1030, 1454, 1800, regions.FilterBottom);
}

TEST(PassRegions, aGuardBandBelowTheScreenIsReadByTheBlurToo)
{
    PassRegions regions = Regions(GuardedFrame({0, 64, 0, 64}), {.BlurRadius = 1.5f});
    CHECK_REGION(0, 0, 1370, 770, regions.Output);
    CHECK_REGION(0, 0, 1370, 777, regions.BlurRows);
    CHECK_REGION(0, 0, 1377, 777, regions.Color);
}

TEST(PassRegions, aFiltersOwnPassesReadFarther)
{
    PassRegions regions = Regions(GuardedFrame(), {.FilterPasses = 1});
    CHECK_REGION(254, 254, 1624, 1026, regions.Color);
    CHECK_REGION(249, 249, 1624, 1026, regions.FilterTop);
    CHECK_REGION(421, 1030, 1459, 1800, regions.FilterBottom);
}

TEST(PassRegions, theSunReadsTwoDsPixelsAroundAndItsSoftness)
{
    FrameView frame = GuardedFrame();
    PassRegions regions = Regions(frame, {.BlurRadius = 4});
    regions.UpdateSun(frame, 1624, 1800, 3.5f);
    CHECK_REGION(58, 58, 406, 256, regions.SunMask);
    CHECK_REGION(58, 55, 406, 256, regions.SunBlurRows);
    CHECK_REGION(55, 55, 406, 256, regions.SunMarch);

    regions.UpdateSun(frame, 1624, 1800, 0.f);
    CHECK_REGION(58, 58, 406, 256, regions.SunMarch);
}

TEST(PassRegions, effectsThatReadFarGetTheWholeTopScreen)
{
    FrameView frame = GuardedFrame();
    PassRegions regions = Regions(frame, {.IsTopScreenWhole = true});
    CHECK_REGION(0, 0, 1624, 1026, regions.Output);
    CHECK_REGION(0, 0, 1624, 1026, regions.Color);
    regions.UpdateSun(frame, 1624, 1800, 1.f);
    CHECK_REGION(0, 0, 406, 256, regions.SunMarch);
}

TEST(PassRegions, theBottomScreenShowsAllColumnsWhenItIsTheWideOne)
{
    PassRegions regions = Regions(GuardedFrame(), {.IsBottomScreenWide = true});
    CHECK_REGION(254, 254, 1624, 1026, regions.Output);
    CHECK_REGION(254, 1030, 1624, 1800, regions.FilterBottom);
}

TEST(PassRegions, lookingAroundTheNarrowScreenCanBeInTheGuardBand)
{
    // The view is 60 columns right of the native screen, so that starts 17 columns into the guard band
    FrameView frame = GuardedFrame({64, 0, 64, 0}, 60);
    PassRegions regions = Regions(frame);
    CHECK_REGION(254, 254, 1624, 1026, regions.Output);
    // from the native columns to the middle of what's shown, for a frame without the camera's window
    CHECK_REGION(186, 1030, 1454, 1800, regions.FilterBottom);

    regions = Regions(frame, {.IsBottomScreenWide = true});
    CHECK_REGION(186, 254, 1624, 1026, regions.Output);
    CHECK_REGION(186, 1030, 1624, 1800, regions.FilterBottom);
}

TEST(PassRegions, aNativeScreenOffTheFrameStillHasTheEdgeColumn)
{
    CHECK_REGION(0, 774, 1198, 1544, Regions(WideFrame({}, 400)).FilterBottom);
}

TEST(PassRegions, aGuardWiderThanTheFrameLeavesAScreen)
{
    // as the quads have it (CoercedFrameGuard)
    CHECK_REGION(342, 0, 1368, 770, Regions(WideFrame({200, 0, 0, 0})).Output);
}

TEST(PassRegions, aOneScreenFrameIsDrawnWhole)
{
    FrameView frame;
    frame.Width = 960;
    frame.Height = 640;
    frame.TopWidth = 240;
    frame.OneScreenHeight = 160;
    PassRegions regions = Regions(frame);
    CHECK_REGION(0, 0, 960, 640, regions.Output);
    CHECK_EQ(0, regions.FilterBottom.Height());
}
