#include "camera/LookBand.h"

#include <algorithm>
#include <cmath>

#include "camera/WideCamera.h"

namespace Frontend
{

using MelonDSAndroid::LookBand;
using MelonDSAndroid::LookLimits;

namespace
{

// a side for a view [pan] toward it, with room ahead while that [isGrowing]: from without the [edge] the zoom step has there up to [limit] past the DS screen
int SideFor(float pan, bool isGrowing, float edge, int limit)
{
    float needed = isGrowing ? pan + LookBandPlanner::STEP : pan;
    int stepped = (int)std::ceil(needed / LookBandPlanner::STEP) * LookBandPlanner::STEP;
    return std::clamp(stepped, -(int)std::ceil(edge), std::max(0, (int)std::ceil(limit - edge)));
}

}

std::optional<LookLimits> UnpackLookLimits(int packed)
{
    if (packed == 0)
        return std::nullopt;
    return LookLimits {packed & 0xFF, (packed >> 8) & 0xFF, (packed >> 16) & 0xFF};
}

void LookBandPlanner::Reset()
{
    Asked.reset();
    SmallerFrames = 0;
}

std::optional<LookBand> LookBandPlanner::Release()
{
    SmallerFrames = 0;
    if (Asked == LookBand {})
        return std::nullopt;
    Asked = LookBand {};
    return Asked;
}

std::optional<LookBand> LookBandPlanner::Update(const WideCamera& camera, int showWidth, float renderZoom)
{
    if (!camera.Look)
        return Release();
    const LookLimits& limits = *camera.Look;
    float wing = (showWidth * renderZoom - DS_SCREEN_WIDTH) / 2.f;
    float margin = (DS_SCREEN_HEIGHT * renderZoom - DS_SCREEN_HEIGHT) / 2.f;
    float headingX = camera.HeadingPan(), headingY = camera.HeadingPanY();
    // the picture trails by a few frames, so a view on its way needs all from where it is to where it goes
    LookBand needed;
    needed.left = SideFor(-std::min(camera.ShownPan(), headingX), headingX < LastHeadingX, wing, limits.left);
    needed.right = SideFor(std::max(camera.ShownPan(), headingX), headingX > LastHeadingX, wing, limits.right);
    needed.top = SideFor(-std::min(camera.ShownPanY(), headingY), headingY < LastHeadingY, margin, limits.rows);
    needed.bottom = SideFor(std::max(camera.ShownPanY(), headingY), headingY > LastHeadingY, margin, limits.rows);
    LastHeadingX = headingX;
    LastHeadingY = headingY;

    if (!Asked)
    {
        Asked = needed;
        return Asked;
    }
    LookBand both {std::max(needed.left, Asked->left), std::max(needed.right, Asked->right), std::max(needed.top, Asked->top),
        std::max(needed.bottom, Asked->bottom)};
    if (both != *Asked)
    {
        SmallerFrames = 0;
        Asked = both;
        return Asked;
    }
    SmallerFrames = needed != *Asked ? SmallerFrames + 1 : 0;
    if (SmallerFrames < HOLD_FRAMES)
        return std::nullopt;
    SmallerFrames = 0;
    Asked = needed;
    return Asked;
}

}
