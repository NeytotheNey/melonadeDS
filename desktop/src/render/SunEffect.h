// Port of SunEffect.kt: a script's sun shadows, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include <memory>

#include "render/PassChain.h"

namespace Frontend
{

class SunEffect
{
public:
    // the sun shadows' march and two softening passes at DS resolution, then the apply pass at the input's
    struct SunPasses;

    SunEffect();
    ~SunEffect();
    SunEffect(const SunEffect&) = delete;
    SunEffect& operator=(const SunEffect&) = delete;

    // the passes, built on the first ask; null if they can't be built
    SunPasses* GetPasses();
    void Render(PassChain& chain, SunPasses& passes, const Sun& sun, const FrameView& frame, bool isBottomScreenWide, const Bloom* lights);

private:
    struct SunCamera;

    std::unique_ptr<SunPasses> BuildSunPasses();
    std::unique_ptr<PrePass> BuildSunLightsApplyPass();

    // built the first time a script asks for sun shadows, and the camera they're marched with, filled for each new frame
    BuiltOnce<SunPasses> SunPassesBuilt;
    std::unique_ptr<SunCamera> SunCameraOfFrame;
    bool HasLoggedSunTarget = false;
    // its apply pass that leaves the lights that are on lit, for bloom's lights
    BuiltOnce<PrePass> SunLightsApplyPass;
};

}
