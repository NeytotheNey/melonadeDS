#include "render/BloomEffect.h"

#include <cstdio>
#include <string>
#include <vector>

namespace Frontend
{

namespace
{

// the bloom's last pass without the glow, and with the haze (BloomCombinePrePassShader)
const char* NO_GLOW_DEFINE = "NO_GLOW";
const char* HAZE_DEFINE = "HAZE";
// the bloom bright passes for 3D-only pixels
const char* ONLY_3D_DEFINE = "ONLY_3D";

}

// the glow's passes at DS-native resolution; a combine pass (CombinePasses) adds it at the input's
struct BloomEffect::BloomPasses
{
    std::unique_ptr<PrePass> Bright, Horizontal, Vertical;
};

BloomEffect::BloomEffect()
    : BloomPassesBuilt([this] { return BuildBloomPasses(); })
{
    for (int variant = 0; variant < BRIGHT_VARIANTS; variant++)
        DepthBrightPasses.emplace_back([this, variant] { return BuildDepthBrightPass(variant); });
    for (int variant = 0; variant < COMBINE_VARIANTS; variant++)
        CombinePasses.emplace_back([this, variant] { return BuildCombinePass(variant); });
}

BloomEffect::~BloomEffect() = default;

BloomEffect::BloomPasses* BloomEffect::GetPasses()
{
    return BloomPassesBuilt.Get();
}

// Runs [bloom] through the combine pass [variant]; a target that cannot be made drops that part, logged once.
void BloomEffect::Render(PassChain& chain, BloomPasses* passes, PrePass* depthBright, int variant, const Bloom& bloom, const FrameView& frame,
    bool isBottomScreenWide)
{
    chain.BeginPasses();
    GLuint glowTexture = passes && (variant & COMBINE_GLOW) ? RenderGlow(chain, *passes, depthBright, bloom, frame, isBottomScreenWide) : 0;
    int combineVariant = glowTexture ? variant : variant & ~COMBINE_GLOW;
    // Without the glow, it's only worth a pass with the haze or the vignette
    PrePass* combine = combineVariant != 0 || bloom.HasVignette() ? GetCombinePass(combineVariant) : nullptr;
    if (!combine)
        return;
    PassTarget& target = chain.NextTarget();
    if (!target.Prepare(chain.InputWidth, chain.InputHeight))
    {
        LogBloomTarget();
        return;
    }

    // The glow's target is linear from when it was made, and no pass reads it with anything else
    if (glowTexture)
    {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, glowTexture);
        glActiveTexture(GL_TEXTURE0);
    }
    bool hasHaze = combineVariant & COMBINE_HAZE;
    if (hasHaze)
        BindDepthTexture(GL_TEXTURE2, frame.DepthTexture);
    glViewport(0, 0, chain.InputWidth, chain.InputHeight);
    chain.BeginRegion(chain.Regions.Output);
    // The vignette darkens towards the corners of the top screen as it's shown, so neither a guard band nor a camera that looks around moves it
    combine->RenderTo(target, chain.InputTexture, chain.InputWidth, chain.InputHeight, frame.TopWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader)
        {
            shader.SetBloom(bloom);
            shader.SetShownScreen(frame);
        });
    chain.EndRegion();
    if (glowTexture)
        UnbindTexture(GL_TEXTURE1);
    if (hasHaze)
        UnbindTexture(GL_TEXTURE2);
    chain.InputTexture = target.Texture;
}

// The current input's bright parts, blurred at DS-native size; 0 if a target cannot be made.
GLuint BloomEffect::RenderGlow(PassChain& chain, BloomPasses& passes, PrePass* depthBright, const Bloom& bloom, const FrameView& frame,
    bool isBottomScreenWide)
{
    int width = frame.TopWidth;
    int height = frame.FrameHeight();
    PrePass& bright = depthBright ? *depthBright : *passes.Bright;
    bool isReady = width > 0 && bright.PrepareTarget(width, height) && passes.Horizontal->PrepareTarget(width, height)
        && passes.Vertical->PrepareTarget(width, height);
    if (!isReady)
    {
        LogBloomTarget();
        return 0;
    }

    glViewport(0, 0, width, height);
    if (depthBright)
        BindDepthTexture(GL_TEXTURE1, frame.DepthTexture);
    bright.Render(chain.InputTexture, chain.InputWidth, chain.InputHeight, width, chain.InputFrame, isBottomScreenWide, [&](const Shader& shader) { shader.SetBloom(bloom); });
    if (depthBright)
        UnbindTexture(GL_TEXTURE1);
    passes.Horizontal->Render(bright.Texture(), width, height, width, chain.InputFrame, isBottomScreenWide, [&](const Shader& shader) { shader.SetBloom(bloom); });
    passes.Vertical->Render(passes.Horizontal->Texture(), width, height, width, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetBloom(bloom); });
    return passes.Vertical->Texture();
}

void BloomEffect::LogBloomTarget()
{
    if (!HasLoggedBloomTarget)
    {
        HasLoggedBloomTarget = true;
        fprintf(stderr, "a bloom target can't be made, so the bloom is left out\n");
    }
}

std::unique_ptr<BloomEffect::BloomPasses> BloomEffect::BuildBloomPasses()
{
    std::unique_ptr<Shader> bright = CreateShaderProgramOrNull(FindShader("BloomBrightPrePassShader"));
    std::unique_ptr<Shader> horizontal = CreateShaderProgramOrNull(FindShader("BloomBlurHorizontalPrePassShader"));
    std::unique_ptr<Shader> vertical = CreateShaderProgramOrNull(FindShader("BloomBlurVerticalPrePassShader"));
    if (!bright || !horizontal || !vertical)
    {
        // The frame is drawn without the glow rather than not at all (what did build goes with the unique_ptrs)
        fprintf(stderr, "bloom shaders failed to build, so the glow is left out\n");
        return nullptr;
    }
    auto passes = std::make_unique<BloomPasses>();
    passes->Bright = std::make_unique<PrePass>(std::move(bright), 1, false);
    passes->Horizontal = std::make_unique<PrePass>(std::move(horizontal), 1, false);
    passes->Vertical = std::make_unique<PrePass>(std::move(vertical), 1, false);
    return passes;
}

// The bright pass [variant], built on first use; falls back to lights-less, then to null.
PrePass* BloomEffect::GetDepthBrightPass(int variant)
{
    PrePass* pass = DepthBrightPasses[variant].Get();
    if (!pass && variant == (BRIGHT_ONLY_3D | BRIGHT_LIGHTS))
        return GetDepthBrightPass(BRIGHT_ONLY_3D);
    return pass;
}

std::unique_ptr<PrePass> BloomEffect::BuildDepthBrightPass(int variant)
{
    std::vector<std::string> defines;
    if (variant & BRIGHT_ONLY_3D)
        defines.push_back(ONLY_3D_DEFINE);
    if (variant & BRIGHT_LIGHTS)
        defines.push_back(LIGHTS_DEFINE);
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("BloomBrightPrePassShader"), ScreenColors::None, defines);
    if (!shader)
    {
        fprintf(stderr, "bloom bright shader (3D only %d, lights %d) failed to build, so what it adds is left out\n",
            (variant & BRIGHT_ONLY_3D) != 0, (variant & BRIGHT_LIGHTS) != 0);
        return nullptr;
    }
    return std::make_unique<PrePass>(std::move(shader), 1, false);
}

// The combine pass variant, built on first use; a failed build drops the glow first, then the haze.
int BloomEffect::PickCombineVariant(bool hasGlow, bool hasHaze, bool hasVignette)
{
    int variant = (hasGlow ? COMBINE_GLOW : 0) | (hasHaze ? COMBINE_HAZE : 0);
    if ((variant & COMBINE_GLOW) && !GetCombinePass(variant))
        variant &= ~COMBINE_GLOW;
    if ((variant & COMBINE_HAZE) && !GetCombinePass(variant))
        variant &= ~COMBINE_HAZE;
    if (variant == 0 && (!hasVignette || !GetCombinePass(0)))
        return NO_COMBINE;
    return variant;
}

// the combine pass [variant] (COMBINE_GLOW and COMBINE_HAZE bits), for its first use; null if it couldn't be built
std::unique_ptr<PrePass> BloomEffect::BuildCombinePass(int variant)
{
    std::vector<std::string> defines;
    if (!(variant & COMBINE_GLOW))
        defines.push_back(NO_GLOW_DEFINE);
    if (variant & COMBINE_HAZE)
        defines.push_back(HAZE_DEFINE);
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("BloomCombinePrePassShader"), ScreenColors::None, defines);
    if (!shader)
    {
        // The frame is drawn without what this variant adds rather than not at all
        fprintf(stderr, "bloom combine shader (glow %d, haze %d) failed to build, so what it adds is left out\n", (variant & COMBINE_GLOW) != 0,
            (variant & COMBINE_HAZE) != 0);
        return nullptr;
    }
    return std::make_unique<PrePass>(std::move(shader), 1, false);
}

}
