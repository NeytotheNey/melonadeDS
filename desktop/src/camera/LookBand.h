// What a DS game's camera asks the core to draw while it looks around, ported from LookBand.kt; not thread-safe.
#pragma once

#include <optional>

#include "renderer/SunGuard.h"

namespace Frontend
{

class WideCamera;

// MelonInstance::getLookLimits's left, right and rows; none for 0, no looking around
std::optional<MelonDSAndroid::LookLimits> UnpackLookLimits(int packed);

// Works out the LookBand to ask for, in steps that grow at once and shrink late, as each change makes the core's textures again.
class LookBandPlanner
{
public:
    // in DS pixels, the band's steps and the room ahead of a moving view
    static constexpr int STEP = 32;
    // frames a smaller band has to be enough for before it's asked for
    static constexpr int HOLD_FRAMES = 30;

    // for a new session: the next frame's band is asked for in any case
    void Reset();
    // no band at once, for a camera that is off or can't look around: what to ask for, or none while that holds
    std::optional<MelonDSAndroid::LookBand> Release();
    // The band to ask for with [camera] in a layout [showWidth] wide drawn for [renderZoom], none while the last one holds; once per presented frame.
    std::optional<MelonDSAndroid::LookBand> Update(const WideCamera& camera, int showWidth, float renderZoom);

private:
    // the band last asked for, none to ask in any case
    std::optional<MelonDSAndroid::LookBand> Asked;
    // frames in a row that needed less than that
    int SmallerFrames = 0;
    float LastHeadingX = 0;
    float LastHeadingY = 0;
};

}
