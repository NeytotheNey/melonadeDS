// PassRegionsTest.kt, case for case: frames at 4x with a 342 wide view, 1368 x 1544 texels without a guard band
#include <algorithm>
#include <cmath>

#include "Test.h"
#include "render/FrameTextureLayout.h"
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

WideWindow WindowAt(float x, float y, float width, float height)
{
    return {.ShowWidth = 342, .FrameWidth = 548, .X = x, .Width = width, .FrameHeight = 288, .Y = y, .Height = height, .ShowHeight = 192, .Screen = {},
        .FrameOffsetX = 87, .FrameOffsetY = 48};
}

// looking 87 columns right of and 48 rows below the middle, with a guard band on the left and on top: 2448 x 2056 texels at 4x
FrameView LookingFrame(const std::optional<WideWindow>& window, const FrameGuard& guard = {64, 0, 32, 0}, int scale = 4)
{
    FrameView frame;
    frame.TopWidth = 548 + guard.left + guard.right;
    frame.TopMargin = 48 + (guard.top + guard.bottom) / 2;
    frame.TopGuard = guard;
    frame.ViewOffsetX = 87;
    frame.ViewOffsetY = 48;
    frame.Window = window;
    frame.Width = frame.TopWidth * scale;
    frame.Height = frame.FrameHeight() * scale;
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

// no window, then the shown part whole and a smaller window in its corners and at a fraction of a column
std::vector<std::optional<WideWindow>> Windows(int width, int margin, int offsetX, int offsetY)
{
    int rows = 192 + 2 * margin;
    auto window = [&](float x, float y, float windowWidth, float windowHeight)
    {
        return WideWindow {.ShowWidth = 342, .FrameWidth = width, .X = x, .Width = windowWidth, .FrameHeight = rows, .Y = y, .Height = windowHeight,
            .ShowHeight = 192, .Screen = {}, .FrameOffsetX = offsetX, .FrameOffsetY = offsetY};
    };
    float smallWidth = width * 0.6f, smallHeight = rows * 0.6f;
    float right = width - smallWidth, bottom = rows - smallHeight;
    return {std::nullopt, window(0, 0, (float)width, (float)rows), window(0, 0, smallWidth, smallHeight), window(right, 0, smallWidth, smallHeight),
        window(0, bottom, smallWidth, smallHeight), window(right, bottom, smallWidth, smallHeight),
        window(right * 0.37f, bottom * 0.37f, smallWidth, smallHeight), window(right / 2, bottom / 2, smallWidth, smallHeight)};
}

// the texels of a quad's coordinates and the one past them that a screen shader reads; coordinates off the texture read its edge texel
PassRegion QuadTexels(const FrameView& frame, float leftU, float rightU, float topV, float bottomV)
{
    auto first = [](float coordinate, int size) { return std::clamp((int)std::floor(coordinate * size) - 1, 0, size - 1); };
    auto end = [](float coordinate, int size) { return std::clamp((int)std::ceil(coordinate * size) + 1, 1, size); };
    return {first(leftU, frame.Width), first(topV, frame.Height), end(rightU, frame.Width), end(bottomV, frame.Height)};
}

bool IsInside(const PassRegion& inner, const PassRegion& region)
{
    return inner.Left >= region.Left && inner.Top >= region.Top && inner.Right <= region.Right && inner.Bottom <= region.Bottom;
}

std::string ShowRegion(const PassRegion& region)
{
    return Tests::Show(IntRect {region.Left, region.Top, region.Right, region.Bottom});
}

// What ScreenRenderer::UpdateScreenCoordinates makes of an app layout's drawing against [regions]; empty if both screens' quads are inside
std::string CheckQuads(const PassRegions& regions, const FrameView& frame, bool isSwapped, bool isWideLayout)
{
    const IntRect topRect {0, 0, 1280, 720}, bottomRect {1280, 0, 640, 480};
    ScreensDrawing drawing = GetScreensDrawing(&topRect, &bottomRect, frame.TopWidth, isWideLayout, isSwapped, 1920.f, frame.TopMargin, frame.ShownGuard(),
        frame.Window ? &*frame.Window : nullptr);
    FrameTextureLayout layout(frame.TopMargin);
    PassRegion top = QuadTexels(frame, drawing.Top->LeftU, drawing.Top->RightU, layout.TopScreenV(drawing.Top->TopRow), layout.TopScreenV(drawing.Top->BottomRow));
    PassRegion bottom = QuadTexels(frame, drawing.Bottom->LeftU, drawing.Bottom->RightU, layout.BottomScreenV(drawing.Bottom->TopRow),
        layout.BottomScreenV(drawing.Bottom->BottomRow));
    if (IsInside(top, regions.Output) && IsInside(bottom, regions.FilterBottom))
        return "";
    return "top " + ShowRegion(top) + " in " + ShowRegion(regions.Output) + ", bottom " + ShowRegion(bottom) + " in " + ShowRegion(regions.FilterBottom)
        + ", frame " + std::to_string(frame.TopWidth) + " margin " + std::to_string(frame.TopMargin) + " guard " + Tests::Show(frame.TopGuard) + " offset "
        + std::to_string(frame.ViewOffsetX) + "," + std::to_string(frame.ViewOffsetY) + " window " + Tests::Show(frame.Window) + " scale "
        + std::to_string(frame.Width / frame.TopWidth) + (isSwapped ? " swapped" : "") + (isWideLayout ? " wide" : "");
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

// the radius pass draws the color's region: the horizontal taps from its pass's texels and the vertical ones from the output's are in it
TEST(PassRegions, theBlurReadsItsRadiusWhereItIsDrawn)
{
    // the texel that a tap [offset] texels from the middle of [texel] reads
    auto tap = [](int texel, float offset, int size) { return std::clamp((int)std::floor(texel + 0.5f + offset), 0, size - 1); };
    for (const FrameView& frame : {WideFrame(), GuardedFrame(), LookingFrame(std::nullopt), LookingFrame(WindowAt(100.5f, 40.25f, 342, 192))})
    {
        int screenRows = frame.Height * frame.TopScreenHeight() / frame.FrameHeight();
        for (float blurRadius : {0.3f, 1.5f, 4.f, 12.f})
        {
            PassRegions regions = Regions(frame, {.BlurRadius = blurRadius});
            float reach = blurRadius * frame.Height / frame.FrameHeight();
            const PassRegion &color = regions.Color, &rows = regions.BlurRows, &output = regions.Output;
            CHECK(tap(rows.Left, -reach, frame.Width) >= color.Left && tap(rows.Right - 1, reach, frame.Width) < color.Right);
            CHECK(rows.Top >= color.Top && rows.Bottom <= color.Bottom);
            CHECK(output.Left >= color.Left && output.Right <= color.Right);
            CHECK(tap(output.Top, -reach, screenRows) >= color.Top && tap(output.Bottom - 1, reach, screenRows) < color.Bottom);
        }
    }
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

// 6 DS pixels are drawn around the window, then come the shader's 2 texels
TEST(PassRegions, lookingAroundOnlyTheWindowIsDrawn)
{
    PassRegions regions = Regions(LookingFrame(WindowAt(100, 40, 342, 192)), {.BlurRadius = 4});
    CHECK_REGION(630, 262, 2050, 1082, regions.Output);
    CHECK_REGION(630, 245, 2050, 1099, regions.BlurRows);
    CHECK_REGION(613, 245, 2067, 1099, regions.Color);

    // between two columns and rows it has both
    CHECK_REGION(630, 262, 2054, 1086, Regions(LookingFrame(WindowAt(100.5f, 40.25f, 342, 192))).Output);
}

TEST(PassRegions, aWindowAtTheFramesEdgeHasNoRoomPastIt)
{
    CHECK_REGION(254, 126, 1650, 922, Regions(LookingFrame(WindowAt(0, 0, 342, 192))).Output);
    CHECK_REGION(1054, 486, 2448, 1282, Regions(LookingFrame(WindowAt(206, 96, 342, 192))).Output);
}

TEST(PassRegions, aWindowPastTheFramesEdgeIsShownAtTheEdge)
{
    CHECK_REGION(254, 126, 1650, 922, Regions(LookingFrame(WindowAt(-50, -50, 342, 192))).Output);
    CHECK_REGION(1054, 486, 2448, 1282, Regions(LookingFrame(WindowAt(300, 200, 342, 192))).Output);
}

TEST(PassRegions, aZoomedOutWindowIsBigger)
{
    CHECK_REGION(470, 198, 2234, 1210, Regions(LookingFrame(WindowAt(60, 24, 427.5f, 240))).Output);
    CHECK_REGION(254, 126, 2448, 1282, Regions(LookingFrame(WindowAt(0, 0, 548, 288))).Output);
}

TEST(PassRegions, lookingAroundTheNarrowTopScreenIsDrawnPastTheWindow)
{
    // The native screen is at column 123 and row 32, 36 columns past the window's left edge
    FrameView frame = LookingFrame(WindowAt(100, 40, 342, 192));
    PassRegions regions = Regions(frame, {.IsBottomScreenWide = true});
    CHECK_REGION(490, 126, 2050, 1082, regions.Output);
    CHECK_REGION(490, 1286, 2050, 2056, regions.FilterBottom);
    CHECK_REGION(490, 1286, 1866, 2056, Regions(frame).FilterBottom);
}

TEST(PassRegions, aFrameWithoutAWindowOfItsOwnIsDrawnAsFarAsItShows)
{
    CHECK_REGION(254, 126, 1754, 898, Regions(LookingFrame(std::nullopt)).Output);

    // one from before a width change
    WideWindow old {.ShowWidth = 342, .FrameWidth = 426, .X = 40, .Width = 342, .FrameHeight = 288, .Y = 48, .Height = 192, .ShowHeight = 192, .Screen = {}};
    CHECK_REGION(254, 126, 2448, 1282, Regions(LookingFrame(old)).Output);
}

TEST(PassRegions, atRestAWindowOfAllThatShowsChangesNothing)
{
    // WideFrame and GuardedFrame have a window of all 342 columns
    FrameView atRest = WideFrame(), guarded = GuardedFrame();
    CHECK_REGION(0, 0, 1368, 770, Regions(atRest, {.BlurRadius = 4}).Output);
    CHECK_REGION(254, 254, 1624, 1026, Regions(guarded, {.BlurRadius = 4}).Output);
    CHECK_REGION(237, 237, 1624, 1026, Regions(guarded, {.BlurRadius = 4}).Color);
    atRest.Window = std::nullopt;
    CHECK_REGION(0, 0, 1368, 770, Regions(atRest, {.BlurRadius = 4}).Output);
    guarded.Window = std::nullopt;
    CHECK_REGION(254, 254, 1624, 1026, Regions(guarded, {.BlurRadius = 4}).Output);
    CHECK_REGION(237, 237, 1624, 1026, Regions(guarded, {.BlurRadius = 4}).Color);
}

TEST(PassRegions, theRegionsAreKeptWhileTheWindowMovesInTheSlack)
{
    PassRegions regions = Regions(LookingFrame(WindowAt(100, 40, 342, 192)));
    CHECK(regions.Covers(LookingFrame(WindowAt(100, 40, 342, 192))));
    CHECK(regions.Covers(LookingFrame(WindowAt(106, 34, 342, 192))));
    CHECK(!regions.Covers(LookingFrame(WindowAt(106.1f, 40, 342, 192))));
    CHECK(!regions.Covers(LookingFrame(WindowAt(100, 33.9f, 342, 192))));
    // zooming in stays inside, zooming out and losing the window don't
    CHECK(regions.Covers(LookingFrame(WindowAt(110, 50, 300, 168))));
    CHECK(!regions.Covers(LookingFrame(WindowAt(90, 36, 362, 203))));
    CHECK(!regions.Covers(LookingFrame(std::nullopt)));
}

TEST(PassRegions, aTopScreenDrawnWholeIsKeptWhereverTheWindowGoes)
{
    PassRegions regions = Regions(LookingFrame(WindowAt(100, 40, 342, 192)), {.IsTopScreenWhole = true});
    CHECK_REGION(0, 0, 2448, 1282, regions.Output);
    CHECK(regions.Covers(LookingFrame(WindowAt(0, 0, 342, 192))));
    CHECK(regions.Covers(LookingFrame(WindowAt(0, 0, 548, 288))));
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

    // EXPAND's camera moves a window over it
    frame.Window = WideWindow {.ShowWidth = 240, .FrameWidth = 300, .X = 20, .Width = 240, .FrameHeight = 200, .Y = 10, .Height = 160, .ShowHeight = 160,
        .Screen = GBA_CAMERA_SCREEN};
    CHECK(regions.Covers(frame));
}

// The vignette's shape: the camera's window keeps its place in the game when a look makes the frame bigger and moves it
TEST(PassRegions, theShownPartGoesWithTheWindow)
{
    auto shown = [](const FrameView& frame) { return std::vector<float> {frame.ShownLeft(), frame.ShownRight(), frame.ShownTop(), frame.ShownBottom()}; };
    FrameView atRest = WideFrame();
    CHECK(shown(atRest) == std::vector<float>({0, 342, 0, 192}));

    // 548 x 288, 87 columns right of and 48 rows below the middle, with a guard band on the left and on top
    FrameView looking;
    looking.TopWidth = 548 + 64;
    looking.TopMargin = 48 + 16;
    looking.TopGuard = {64, 0, 32, 0};
    looking.ViewOffsetX = 87;
    looking.ViewOffsetY = 48;
    looking.Window = WideWindow {.ShowWidth = 342, .FrameWidth = 548, .X = 16, .Width = 342, .FrameHeight = 288, .Y = 0, .Height = 192, .ShowHeight = 192,
        .Screen = {}, .FrameOffsetX = 87, .FrameOffsetY = 48};
    CHECK(shown(looking) == std::vector<float>({80, 422, 32, 224}));
    CHECK_EQ(atRest.NativeLeft() - (int)atRest.ShownLeft(), looking.NativeLeft() - (int)looking.ShownLeft());
    CHECK_EQ(atRest.NativeTop() - (int)atRest.ShownTop(), looking.NativeTop() - (int)looking.ShownTop());

    // without a window the DS rows of the part that has the native screen in the middle
    looking.Window = std::nullopt;
    CHECK(shown(looking) == std::vector<float>({64, 438, 32, 224}));

    // a GBA game's, whose screen has 160 rows
    FrameView gba;
    gba.TopWidth = 240;
    gba.OneScreenHeight = 160;
    CHECK(shown(gba) == std::vector<float>({0, 240, 0, 160}));
}

TEST(PassRegions, theScreensQuadsStayInsideTheRegions)
{
    const FrameGuard guards[] = {{}, {64, 64, 64, 64}, {64, 0, 64, 0}, {0, 64, 0, 64}, {32, 0, 0, 0}, {0, 0, 0, 48}};
    const std::pair<int, int> offsets[] = {{0, 0}, {60, 24}, {-90, -30}, {248, 96}};
    int checked = 0;
    for (int shownWidth : {256, 342, 426, 512, 768}) for (int shownMargin : {0, 16, 48}) for (const FrameGuard& guard : guards) for (auto [offsetX, offsetY] : offsets)
    {
        for (const std::optional<WideWindow>& window : Windows(shownWidth, shownMargin, offsetX, offsetY)) for (int scale = 1; scale <= 8; scale++)
        {
            FrameView frame;
            frame.TopWidth = shownWidth + guard.left + guard.right;
            frame.TopMargin = shownMargin + (guard.top + guard.bottom) / 2;
            frame.TopGuard = guard;
            frame.ViewOffsetX = offsetX;
            frame.ViewOffsetY = offsetY;
            frame.Window = window;
            frame.Width = frame.TopWidth * scale;
            frame.Height = frame.FrameHeight() * scale;
            for (bool isSwapped : {false, true}) for (bool isWideLayout : {false, true})
            {
                std::string fault = CheckQuads(Regions(frame, {.IsBottomScreenWide = isSwapped}), frame, isSwapped, isWideLayout);
                if (!fault.empty())
                    return Tests::Fail(__FILE__, __LINE__, fault);
                checked++;
            }
        }
    }
    CHECK_EQ(5 * 3 * 6 * 4 * 8 * 8 * 2 * 2, checked);
}

TEST(PassRegions, aCoveredWindowsQuadsStayInsideTheRegionsOfTheOneBefore)
{
    int kept = 0, left = 0;
    for (const FrameGuard& guard : {FrameGuard {}, FrameGuard {64, 0, 32, 0}}) for (const std::optional<WideWindow>& window : Windows(548, 48, 87, 48))
    {
        for (int dx = -8; dx <= 8; dx++) for (int dy = -8; dy <= 8; dy += 4) for (float zoom : {0.98f, 1.f, 1.02f}) for (int scale = 1; scale <= 4; scale++)
        {
            if (!window)
                continue;
            WideWindow moved = *window;
            moved.X += dx * 0.9f;
            moved.Y += dy * 0.9f;
            moved.Width *= zoom;
            moved.Height *= zoom;
            FrameView frame = LookingFrame(moved, guard, scale);
            for (bool isSwapped : {false, true})
            {
                PassRegions regions = Regions(LookingFrame(window, guard, scale), {.IsBottomScreenWide = isSwapped});
                if (!regions.Covers(frame))
                {
                    left++;
                    continue;
                }
                std::string fault = CheckQuads(regions, frame, isSwapped, false);
                if (!fault.empty())
                    return Tests::Fail(__FILE__, __LINE__, fault);
                kept++;
            }
        }
    }
    CHECK(kept > 1000 && left > 1000);
}
