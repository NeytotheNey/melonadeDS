#include "render/PassRegions.h"

#include <algorithm>
#include <cmath>

#include "layout/LayoutGeometry.h"
#include "render/FrameTextureLayout.h"

namespace Frontend
{

namespace
{

// How many texels past the texel it samples a screen shader reads: one, and one more for a sample on a screen's edge
constexpr int SCREEN_SHADER_REACH = 2;
// the same for a filter's pre-pass at scale 1: FXAA's 4, and one more for the linear filter
constexpr int FILTER_PASS_REACH = 5;
// the most rows and columns the sun shadow's blur reads to each side (SunShaders' SUN_MAX_SOFTNESS)
constexpr int SUN_MAX_SOFTNESS = 8;
// the DS pixels drawn around the camera's window, which the right stick (WideCamera::PAN_SPEED) moves 5 of while a 60 fps frame shows
constexpr int WINDOW_SLACK = 6;

int CeilDiv(int value, int divisor)
{
    return (value + divisor - 1) / divisor;
}

// the top screen without the guard band, or [window] of it with [slack] around it, as ScreenRenderer::UpdateScreenCoordinates takes it
PassRegion ShownPart(const FrameView& frame, const WideWindow* window, int slack)
{
    MelonDSAndroid::FrameGuard guard = CoercedFrameGuard(frame.ShownGuard(), frame.TopWidth, frame.TopMargin);
    PassRegion all {guard.left, guard.top, frame.TopWidth - guard.right, frame.TopScreenHeight() - guard.bottom};
    if (!UsableWideWindow(window, all.Width()))
        return all;
    // a window past an edge is shown at that edge
    int left = (int)std::floor(std::min(window->X, all.Width() - window->Width)) - slack;
    int top = (int)std::floor(std::min(window->Y, all.Height() - window->Height)) - slack;
    int right = (int)std::ceil(std::max(window->X, 0.f) + window->Width) + slack;
    int bottom = (int)std::ceil(std::max(window->Y, 0.f) + window->Height) + slack;
    return {std::max(guard.left + left, all.Left), std::max(guard.top + top, all.Top), std::min(guard.left + right, all.Right),
        std::min(guard.top + bottom, all.Bottom)};
}

// the texels of the frame's columns and rows given in DS pixels, with the screen shader's reach
PassRegion ScreenRegion(int left, int top, int right, int bottom, const FrameView& frame, int width, int height)
{
    // A screen that's off the frame shows the frame's edge column
    int firstColumn = std::clamp(left, 0, frame.TopWidth - 1);
    int endColumn = std::clamp(right, 1, frame.TopWidth);
    return PassRegion::Of(firstColumn * width / frame.TopWidth - SCREEN_SHADER_REACH,
        std::max(top, 0) * height / frame.FrameHeight() - SCREEN_SHADER_REACH,
        CeilDiv(endColumn * width, frame.TopWidth) + SCREEN_SHADER_REACH,
        CeilDiv(bottom * height, frame.FrameHeight()) + SCREEN_SHADER_REACH, width, height);
}

}

PassRegion PassRegion::Of(int left, int top, int right, int bottom, int targetWidth, int targetHeight)
{
    PassRegion region;
    region.Left = std::clamp(left, 0, targetWidth);
    region.Top = std::clamp(top, 0, targetHeight);
    region.Right = std::clamp(right, region.Left, targetWidth);
    region.Bottom = std::clamp(bottom, region.Top, targetHeight);
    return region;
}

PassRegion PassRegion::Grown(int columns, int rows, int targetWidth, int screenRows) const
{
    int end = std::max(Bottom, std::min(Bottom + rows, screenRows));
    return Of(Left - columns, Top - rows, Right + columns, end, targetWidth, end);
}

void PassRegions::Update(const FrameView& frame, int width, int height, bool isBottomScreenWide, bool isTopScreenWhole, float blurRadius, int filterPasses)
{
    int frameWidth = frame.TopWidth;
    bool isDrawnWhole = isTopScreenWhole || frame.OneScreenHeight > 0;
    DrawnPart = ShownPart(frame, !isDrawnWhole && frame.Window ? &*frame.Window : nullptr, WINDOW_SLACK);
    // The narrow screen's columns: the native ones, or the middle of what's shown without the camera's window
    MelonDSAndroid::FrameGuard guard = CoercedFrameGuard(frame.ShownGuard(), frameWidth, frame.TopMargin);
    int shownColumns = frameWidth - guard.right - guard.left;
    int middleLeft = guard.left + (shownColumns - DS_SCREEN_WIDTH) / 2;
    int narrowLeft = std::min(frame.NativeLeft(), middleLeft);
    // one more column for a middle between two
    int narrowRight = std::max(frame.NativeLeft(), middleLeft) + shownColumns % 2 + DS_SCREEN_WIDTH;

    if (isDrawnWhole)
        Output = ScreenRegion(0, 0, frameWidth, frame.TopScreenHeight(), frame, width, height);
    else if (isBottomScreenWide)
        // The camera can have taken the native screen past what's shown
        Output = ScreenRegion(std::min(DrawnPart.Left, narrowLeft), std::min(DrawnPart.Top, frame.NativeTop()), std::max(DrawnPart.Right, narrowRight),
            std::max(DrawnPart.Bottom, frame.NativeTop() + DS_SCREEN_HEIGHT), frame, width, height);
    else
        Output = ScreenRegion(DrawnPart.Left, DrawnPart.Top, DrawnPart.Right, DrawnPart.Bottom, frame, width, height);

    int screenRows = height * frame.TopScreenHeight() / frame.FrameHeight();
    // The farthest tap is the radius away, and the linear filter reads one texel more
    int reach = blurRadius > 0.f ? (int)std::min(std::ceil(blurRadius * height / frame.FrameHeight()), (float)(width + height)) + 1 : 0;
    BlurRows = Output.Grown(0, reach, width, screenRows);
    Color = BlurRows.Grown(reach, 0, width, screenRows);

    int filterReach = filterPasses * FILTER_PASS_REACH;
    FilterTop = Color.Grown(filterReach, filterReach, width, screenRows);
    int bottomLeft = isBottomScreenWide ? std::min(DrawnPart.Left, narrowLeft) : narrowLeft;
    int bottomRight = isBottomScreenWide ? std::max(DrawnPart.Right, narrowRight) : narrowRight;
    FilterBottom = ScreenRegion(bottomLeft, frame.TopScreenHeight() + FrameTextureLayout::SCREEN_GAP, bottomRight, frame.FrameHeight(), frame, width, height)
                       .Grown(filterReach, 0, width, height);
}

bool PassRegions::Covers(const FrameView& frame) const
{
    PassRegion shown = ShownPart(frame, frame.Window ? &*frame.Window : nullptr, 0);
    return shown.Left >= DrawnPart.Left && shown.Top >= DrawnPart.Top && shown.Right <= DrawnPart.Right && shown.Bottom <= DrawnPart.Bottom;
}

void PassRegions::UpdateSun(const FrameView& frame, int width, int height, float softness)
{
    int dsWidth = frame.TopWidth, dsHeight = frame.TopScreenHeight(), frameHeight = frame.FrameHeight();
    // The apply pass reads the two DS pixels on each axis that are around its own
    SunMask = PassRegion::Of(Color.Left * dsWidth / width - 1, Color.Top * frameHeight / height - 1, CeilDiv(Color.Right * dsWidth, width) + 1,
        CeilDiv(Color.Bottom * frameHeight, height) + 1, dsWidth, dsHeight);
    int reach = (int)std::clamp(softness, 0.f, (float)SUN_MAX_SOFTNESS);
    SunBlurRows = SunMask.Grown(0, reach, dsWidth, dsHeight);
    SunMarch = SunBlurRows.Grown(reach, 0, dsWidth, dsHeight);
}

}
