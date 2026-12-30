// What a DS game's camera asks the core to draw while it looks around, ported from LookBand.kt; not thread-safe.
#pragma once

#include <optional>

#include "renderer/LookAround.h"

namespace Frontend
{

class WideCamera;

// MelonInstance::getLookLimits's left, right and rows; none for 0, no looking around
std::optional<MelonDSAndroid::LookLimits> UnpackLookLimits(int packed);

// Works out the LookBand to ask for; the core picks the view that holds it (MelonDSAndroid::LookView).
class LookBandPlanner
{
public:
    // frames an axis has to be in the middle for before its band goes
    static constexpr int HOLD_FRAMES = 120;

    // for a new session: the next frame's band is asked for in any case
    void Reset() { Asked.reset(); }
    // no band at once, for a camera that is off or can't look around: what to ask for, or none while that holds
    std::optional<MelonDSAndroid::LookBand> Release();
    // the band to ask for with [camera], none while the last one holds; once per presented frame
    std::optional<MelonDSAndroid::LookBand> Update(const WideCamera& camera);

private:
    // the columns (or rows) needed toward the left (or top) and the other side
    struct Axis
    {
        int Low = 0;
        int High = 0;
        int FramesInMiddle = 0;

        void Update(float shownPan, float headingPan);
    };
    std::optional<MelonDSAndroid::LookBand> Ask();

    // the band last asked for, none to ask in any case
    std::optional<MelonDSAndroid::LookBand> Asked;
    Axis X;
    Axis Y;
};

}
