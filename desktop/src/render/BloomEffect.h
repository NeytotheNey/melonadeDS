// Port of BloomEffect.kt: a script's glow, haze and vignette, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include <vector>

#include "render/EffectPrograms.h"
#include "render/PassChain.h"

namespace Frontend
{

class BloomEffect
{
public:
    explicit BloomEffect(EffectPrograms& programs);

    // the variants to draw with, picked before Render
    BloomChoice Choice;

    void Render(PassChain& chain, const Bloom& bloom, const FrameView& frame, bool isBottomScreenWide);

private:
    // the glow's passes at DS-native resolution; a combine pass (CombinePasses) adds it at the input's
    struct BloomPasses
    {
        explicit BloomPasses(const ProgramList& programs) : Bright(programs[0]), Horizontal(programs[1]), Vertical(programs[2]) {}

        EffectPass Bright, Horizontal, Vertical;
    };

    GLuint RenderGlow(PassChain& chain, BloomPasses& passes, const Bloom& bloom, const FrameView& frame, bool isBottomScreenWide);
    void LogBloomTarget();

    EffectPasses<BloomPasses> GlowPasses;
    // by the variant's bits; the bright pass without depth is GlowPasses' own
    std::vector<EffectPasses<EffectPass>> DepthBrightPasses, CombinePasses;
    // a target that can't be made is only logged once
    bool HasLoggedBloomTarget = false;
};

}
