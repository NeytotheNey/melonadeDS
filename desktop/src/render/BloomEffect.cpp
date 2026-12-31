#include "render/BloomEffect.h"

#include <cstdio>

namespace Frontend
{

BloomEffect::BloomEffect(EffectPrograms& programs)
    : Choice(programs), GlowPasses(programs, ProgramSet::Bloom)
{
    for (ProgramSet set : BRIGHT_SETS)
        DepthBrightPasses.emplace_back(programs, set);
    for (ProgramSet set : COMBINE_SETS)
        CombinePasses.emplace_back(programs, set);
}

// Draws [bloom] over the current input through the passes of Choice; a target that can't be made drops the effect, logged once.
void BloomEffect::Render(PassChain& chain, const Bloom& bloom, const FrameView& frame, bool isBottomScreenWide)
{
    chain.BeginPasses();
    BloomPasses* passes = Choice.HasGlow() ? GlowPasses.Get() : nullptr;
    GLuint glowTexture = passes ? RenderGlow(chain, *passes, bloom, frame, isBottomScreenWide) : 0;
    // Without the glow, it's only worth a pass with the haze or the vignette
    PrePass* combine = glowTexture || Choice.HasHaze() || bloom.HasVignette() ? CombinePasses[Choice.Combine()].Get() : nullptr;
    if (!combine)
        return;
    PassTarget& target = chain.NextTarget();
    if (!target.Prepare(chain.InputWidth, chain.InputHeight))
    {
        LogBloomTarget();
        return;
    }

    // The glow's target is linear from when it was made, and no pass reads it with anything else
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, glowTexture);
    // With no texture a variant that has the glow or the haze too reads black, which adds nothing
    UnbindTexture(GL_TEXTURE2);
    if (Choice.HasHaze())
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
    UnbindTexture(GL_TEXTURE1);
    UnbindTexture(GL_TEXTURE2);
    chain.InputTexture = target.Texture;
}

// The current input's bright parts, blurred at DS-native size; 0 if a target cannot be made.
GLuint BloomEffect::RenderGlow(PassChain& chain, BloomPasses& passes, const Bloom& bloom, const FrameView& frame, bool isBottomScreenWide)
{
    PrePass* depthBright = Choice.Bright() != 0 ? DepthBrightPasses[Choice.Bright()].Get() : nullptr;
    int width = frame.TopWidth;
    int height = frame.FrameHeight();
    PrePass& bright = depthBright ? *depthBright : passes.Bright;
    bool isReady = width > 0 && bright.PrepareTarget(width, height) && passes.Horizontal.PrepareTarget(width, height)
        && passes.Vertical.PrepareTarget(width, height);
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
    passes.Horizontal.Render(bright.Texture(), width, height, width, chain.InputFrame, isBottomScreenWide, [&](const Shader& shader) { shader.SetBloom(bloom); });
    passes.Vertical.Render(passes.Horizontal.Texture(), width, height, width, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetBloom(bloom); });
    return passes.Vertical.Texture();
}

void BloomEffect::LogBloomTarget()
{
    if (!HasLoggedBloomTarget)
    {
        HasLoggedBloomTarget = true;
        fprintf(stderr, "a bloom target can't be made, so the bloom is left out\n");
    }
}

}
