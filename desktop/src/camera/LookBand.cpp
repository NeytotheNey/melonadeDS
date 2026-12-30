#include "camera/LookBand.h"

#include <algorithm>
#include <cmath>

#include "camera/WideCamera.h"

namespace Frontend
{

using MelonDSAndroid::LookBand;
using MelonDSAndroid::LookLimits;

// how far ahead of the shown pan a band goes, in DS pixels: within the room the core's view has besides the window
static constexpr float MAX_AHEAD = 48.f;

std::optional<LookLimits> UnpackLookLimits(int packed)
{
    if (packed == 0)
        return std::nullopt;
    return LookLimits {packed & 0xFF, (packed >> 8) & 0xFF, (packed >> 16) & 0xFF};
}

std::optional<LookBand> LookBandPlanner::Release()
{
    X = {};
    Y = {};
    return Ask();
}

std::optional<LookBand> LookBandPlanner::Update(const WideCamera& camera)
{
    if (!camera.Look)
        return Release();
    X.Update(camera.ShownPan(), camera.HeadingPan());
    Y.Update(camera.ShownPanY(), camera.HeadingPanY());
    return Ask();
}

std::optional<LookBand> LookBandPlanner::Ask()
{
    LookBand band {X.Low, X.High, Y.Low, Y.High};
    if (Asked == band)
        return std::nullopt;
    Asked = band;
    return Asked;
}

void LookBandPlanner::Axis::Update(float shownPan, float headingPan)
{
    // the picture trails by a few frames, so a view on its way needs all from where it is to where it goes
    float heading = std::clamp(headingPan, shownPan - MAX_AHEAD, shownPan + MAX_AHEAD);
    int neededLow = (int)std::ceil(-std::min(shownPan, heading)), neededHigh = (int)std::ceil(std::max(shownPan, heading));
    FramesInMiddle = neededLow == 0 && neededHigh == 0 ? FramesInMiddle + 1 : 0;
    // in the middle the last band stays for a while, as the core makes its textures again without one
    if (FramesInMiddle == 0 || FramesInMiddle >= HOLD_FRAMES)
    {
        Low = neededLow;
        High = neededHigh;
    }
}

}
