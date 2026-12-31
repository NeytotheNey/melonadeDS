#include "render/ShadeEffect.h"

#include <cstdio>

namespace Frontend
{

// Shading through [passes]: depth downsampled and blurred, then compared per pixel; a failed target skips it.
void ShadeEffect::Render(PassChain& chain, ShadePasses& passes, const Shade& shade, const FrameView& frame, bool isBottomScreenWide, const std::optional<Bloom>& bloom)
{
    chain.BeginPasses();
    // Without its own apply pass, the lights are shaded like the rest
    PrePass* lightsApply = Choice.LeavesLights() ? LightsApplyPass.Get() : nullptr;
    PrePass& apply = lightsApply ? *lightsApply : passes.Apply;
    PassTarget& target = chain.NextTarget();
    // The depth texture is the frame's width by the top half's rows at internal scale, wings and margin included.
    int scale = frame.FrameHeight() > 0 ? frame.Height / frame.FrameHeight() : 0;
    int dsWidth = frame.TopWidth;
    int dsHeight = frame.TopScreenHeight();
    int depthWidth = frame.Width;
    int depthHeight = dsHeight * scale;
    bool isReady = scale > 0 && dsWidth > 0 && passes.Downsample.PrepareTarget(dsWidth, dsHeight) && passes.Horizontal.PrepareTarget(dsWidth, dsHeight)
        && passes.Vertical.PrepareTarget(dsWidth, dsHeight) && target.Prepare(chain.InputWidth, chain.InputHeight);
    if (!isReady)
    {
        if (!HasLoggedShadeTarget)
        {
            HasLoggedShadeTarget = true;
            fprintf(stderr, "a shading target can't be made, so the shading is left out\n");
        }
        return;
    }

    glViewport(0, 0, dsWidth, dsHeight);
    passes.Downsample.Render(frame.DepthTexture, depthWidth, depthHeight, dsWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetShade(shade); });
    passes.Horizontal.Render(passes.Downsample.Texture(), dsWidth, dsHeight, dsWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetShade(shade); });
    passes.Vertical.Render(passes.Horizontal.Texture(), dsWidth, dsHeight, dsWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetShade(shade); });

    BindDepthTexture(GL_TEXTURE1, frame.DepthTexture);
    // Nearest too, as its bytes are a depth that can't be mixed
    BindDepthTexture(GL_TEXTURE2, passes.Vertical.Texture());
    glViewport(0, 0, chain.InputWidth, chain.InputHeight);
    chain.BeginRegion(chain.Regions.Color);
    apply.RenderTo(target, chain.InputTexture, chain.InputWidth, chain.InputHeight, frame.TopWidth, chain.InputFrame, isBottomScreenWide, [&](const Shader& shader) {
        if (lightsApply && bloom)
            shader.SetBloom(*bloom);
        shader.SetShade(shade);
    });
    chain.EndRegion();
    UnbindTexture(GL_TEXTURE1);
    UnbindTexture(GL_TEXTURE2);
    chain.InputTexture = target.Texture;
}

}
