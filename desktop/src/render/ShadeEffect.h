// Port of ShadeEffect.kt: a script's shading, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include "render/EffectPrograms.h"
#include "render/PassChain.h"

namespace Frontend
{

class ShadeEffect
{
public:
    // the shading's downsample and two blur passes at DS resolution, then the apply pass at the input's
    struct ShadePasses
    {
        explicit ShadePasses(const ProgramList& programs) : Downsample(programs[0]), Horizontal(programs[1]), Vertical(programs[2]), Apply(programs[3]) {}

        EffectPass Downsample, Horizontal, Vertical, Apply;
    };

    explicit ShadeEffect(EffectPrograms& programs)
        : Choice(programs, ProgramSet::Shade, ProgramSet::ShadeLights), Passes(programs, ProgramSet::Shade), LightsApplyPass(programs, ProgramSet::ShadeLights) {}

    // what to draw with, picked before GetPasses and Render
    LitChoice Choice;

    // the passes, null while their programs are built and if that failed
    ShadePasses* GetPasses() { return Passes.Get(); }
    void Render(PassChain& chain, ShadePasses& passes, const Shade& shade, const FrameView& frame, bool isBottomScreenWide, const std::optional<Bloom>& bloom);

private:
    EffectPasses<ShadePasses> Passes;
    // the apply pass that leaves the lights that are on lit, for bloom's lights
    EffectPasses<EffectPass> LightsApplyPass;
    // a target that can't be made is only logged once
    bool HasLoggedShadeTarget = false;
};

}
