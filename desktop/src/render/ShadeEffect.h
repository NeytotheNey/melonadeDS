// Port of ShadeEffect.kt: a script's shading, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include <memory>

#include "render/PassChain.h"

namespace Frontend
{

class ShadeEffect
{
public:
    // the shading's downsample and two blur passes at DS resolution, then the apply pass at the input's
    struct ShadePasses;

    ShadeEffect();
    ~ShadeEffect();
    ShadeEffect(const ShadeEffect&) = delete;
    ShadeEffect& operator=(const ShadeEffect&) = delete;

    // the passes, built on the first ask; null if they can't be built
    ShadePasses* GetPasses();
    void Render(PassChain& chain, ShadePasses& passes, const Shade& shade, const FrameView& frame, bool isBottomScreenWide, const Bloom* lights);

private:
    std::unique_ptr<ShadePasses> BuildShadePasses();
    std::unique_ptr<PrePass> BuildShadeLightsApplyPass();

    // built the first time a script asks for shading; a target that can't be made is only logged once
    BuiltOnce<ShadePasses> ShadePassesBuilt;
    bool HasLoggedShadeTarget = false;
    // its apply pass that leaves the lights that are on lit, for bloom's lights
    BuiltOnce<PrePass> ShadeLightsApplyPass;
};

}
