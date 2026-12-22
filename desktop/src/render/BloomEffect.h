// Port of BloomEffect.kt: a script's glow, haze and vignette, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include <memory>
#include <vector>

#include "render/PassChain.h"

namespace Frontend
{

class BloomEffect
{
public:
    // the glow's passes at DS-native resolution; a combine pass (CombinePasses) adds it at the input's
    struct BloomPasses;

    // the bright pass's variants that read the frame's depth, as bits of an index into DepthBrightPasses
    static constexpr int BRIGHT_ONLY_3D = 1;
    static constexpr int BRIGHT_LIGHTS = 2;
    // the combine pass's variants, as bits of an index into CombinePasses; -1 is no combine pass
    static constexpr int COMBINE_GLOW = 1;
    static constexpr int COMBINE_HAZE = 2;
    static constexpr int NO_COMBINE = -1;

    BloomEffect();
    ~BloomEffect();
    BloomEffect(const BloomEffect&) = delete;
    BloomEffect& operator=(const BloomEffect&) = delete;

    // the glow's passes, built on the first ask; null if they can't be built
    BloomPasses* GetPasses();
    void Render(PassChain& chain, BloomPasses* passes, PrePass* depthBright, int variant, const Bloom& bloom, const FrameView& frame,
        bool isBottomScreenWide);
    int PickCombineVariant(bool hasGlow, bool hasHaze, bool hasVignette);
    PrePass* GetDepthBrightPass(int variant);

private:
    static constexpr int COMBINE_VARIANTS = 4;
    static constexpr int BRIGHT_VARIANTS = 4;

    GLuint RenderGlow(PassChain& chain, BloomPasses& passes, PrePass* depthBright, const Bloom& bloom, const FrameView& frame, bool isBottomScreenWide);
    void LogBloomTarget();
    std::unique_ptr<BloomPasses> BuildBloomPasses();
    std::unique_ptr<PrePass> BuildDepthBrightPass(int variant);
    PrePass* GetCombinePass(int variant) { return CombinePasses[variant].Get(); }
    std::unique_ptr<PrePass> BuildCombinePass(int variant);

    // built on a script's first glow, with the bright and combine pass variants; failed targets are logged once
    BuiltOnce<BloomPasses> BloomPassesBuilt;
    std::vector<BuiltOnce<PrePass>> DepthBrightPasses;
    std::vector<BuiltOnce<PrePass>> CombinePasses;
    bool HasLoggedBloomTarget = false;
};

}
