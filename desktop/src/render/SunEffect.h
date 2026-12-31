// Port of SunEffect.kt: a script's sun shadows, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include <array>

#include "render/EffectPrograms.h"
#include "render/PassChain.h"

namespace Frontend
{

class SunEffect
{
public:
    // the sun shadows' march and two softening passes at DS resolution, then the apply pass at the input's
    struct SunPasses
    {
        explicit SunPasses(const ProgramList& programs) : March(programs[0]), Horizontal(programs[1]), Vertical(programs[2]), Apply(programs[3]) {}

        EffectPass March, Horizontal, Vertical, Apply;
    };

    explicit SunEffect(EffectPrograms& programs)
        : Choice(programs, ProgramSet::Sun, ProgramSet::SunLights), Passes(programs, ProgramSet::Sun), LightsApplyPass(programs, ProgramSet::SunLights) {}

    // what to draw with, picked before GetPasses and Render
    LitChoice Choice;

    // the passes, null while their programs are built and if that failed
    SunPasses* GetPasses() { return Passes.Get(); }
    void Render(PassChain& chain, SunPasses& passes, const Sun& sun, const FrameView& frame, bool isBottomScreenWide, const std::optional<Bloom>& bloom);

private:
    // the frame's depth camera as the passes take it (Shader::SetSun), filled for each new frame
    struct SunCamera
    {
        std::array<float, 16> Projection {};
        std::array<float, 16> Inverse {};
        std::array<float, 4> Viewport {};

        // [frame]'s depth camera with its viewport in DS pixels of the depth texture; false if unusable.
        bool Set(const FrameView& frame);
    };

    EffectPasses<SunPasses> Passes;
    // the apply pass that leaves the lights that are on lit, for bloom's lights
    EffectPasses<EffectPass> LightsApplyPass;
    SunCamera CameraOfFrame;
    // a target that can't be made is only logged once
    bool HasLoggedSunTarget = false;
};

}
