// Port of TiltShiftEffect.kt: a script's tilt-shift blur and color boost, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include <memory>

#include "render/PassChain.h"

namespace Frontend
{

class TiltShiftEffect
{
public:
    struct TiltShiftPasses
    {
        std::unique_ptr<PrePass> Horizontal, Vertical;
    };

    TiltShiftEffect();
    TiltShiftEffect(const TiltShiftEffect&) = delete;
    TiltShiftEffect& operator=(const TiltShiftEffect&) = delete;

    // the blur's passes, built on the first ask; null if they can't be built
    TiltShiftPasses* GetPasses() { return TiltShiftPassesBuilt.Get(); }
    // the color boost's one pass, built on the first ask; null if it can't be built
    PrePass* GetColorPass() { return TiltShiftColorPass.Get(); }

private:
    std::unique_ptr<TiltShiftPasses> BuildTiltShiftPasses();
    std::unique_ptr<PrePass> BuildTiltShiftColorPass();

    // built the first time a script asks for the blur, so that everyone else pays nothing for it; null if it can't be built
    BuiltOnce<TiltShiftPasses> TiltShiftPassesBuilt;
    // the same for a script that only asks for the color boost right now, which needs none of the above
    BuiltOnce<PrePass> TiltShiftColorPass;
};

}
