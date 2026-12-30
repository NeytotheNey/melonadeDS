#include "render/ShadeEffect.h"

#include <cstdio>

namespace Frontend
{

// the shading's downsample and two blur passes at DS resolution, then the apply pass at the input's
struct ShadeEffect::ShadePasses
{
    std::unique_ptr<PrePass> Downsample, Horizontal, Vertical, Apply;
};

ShadeEffect::ShadeEffect()
    : ShadePassesBuilt([this] { return BuildShadePasses(); }),
      ShadeLightsApplyPass([this] { return BuildShadeLightsApplyPass(); })
{
}

ShadeEffect::~ShadeEffect() = default;

ShadeEffect::ShadePasses* ShadeEffect::GetPasses()
{
    return ShadePassesBuilt.Get();
}

// Shading through [passes]: depth downsampled and blurred, then compared per pixel; a failed target skips it.
void ShadeEffect::Render(PassChain& chain, ShadePasses& passes, const Shade& shade, const FrameView& frame, bool isBottomScreenWide, const Bloom* lights)
{
    chain.BeginPasses();
    // Without its own apply pass, the lights are shaded like the rest
    PrePass* lightsApply = lights ? ShadeLightsApplyPass.Get() : nullptr;
    PrePass& apply = lightsApply ? *lightsApply : *passes.Apply;
    PassTarget& target = chain.NextTarget();
    // The depth texture is the frame's width by the top half's rows at internal scale, wings and margin included.
    int scale = frame.FrameHeight() > 0 ? frame.Height / frame.FrameHeight() : 0;
    int dsWidth = frame.TopWidth;
    int dsHeight = frame.TopScreenHeight();
    int depthWidth = frame.Width;
    int depthHeight = dsHeight * scale;
    bool isReady = scale > 0 && dsWidth > 0 && passes.Downsample->PrepareTarget(dsWidth, dsHeight) && passes.Horizontal->PrepareTarget(dsWidth, dsHeight)
        && passes.Vertical->PrepareTarget(dsWidth, dsHeight) && target.Prepare(chain.InputWidth, chain.InputHeight);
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
    passes.Downsample->Render(frame.DepthTexture, depthWidth, depthHeight, dsWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetShade(shade); });
    passes.Horizontal->Render(passes.Downsample->Texture(), dsWidth, dsHeight, dsWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetShade(shade); });
    passes.Vertical->Render(passes.Horizontal->Texture(), dsWidth, dsHeight, dsWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetShade(shade); });

    BindDepthTexture(GL_TEXTURE1, frame.DepthTexture);
    // Nearest too, as its bytes are a depth that can't be mixed
    BindDepthTexture(GL_TEXTURE2, passes.Vertical->Texture());
    glViewport(0, 0, chain.InputWidth, chain.InputHeight);
    chain.BeginRegion(chain.Regions.Color);
    apply.RenderTo(target, chain.InputTexture, chain.InputWidth, chain.InputHeight, frame.TopWidth, chain.InputFrame, isBottomScreenWide, [&](const Shader& shader) {
        if (lightsApply && lights)
            shader.SetBloom(*lights);
        shader.SetShade(shade);
    });
    chain.EndRegion();
    UnbindTexture(GL_TEXTURE1);
    UnbindTexture(GL_TEXTURE2);
    chain.InputTexture = target.Texture;
}

std::unique_ptr<ShadeEffect::ShadePasses> ShadeEffect::BuildShadePasses()
{
    std::unique_ptr<Shader> downsample = CreateShaderProgramOrNull(FindShader("ShadeDownsamplePrePassShader"));
    std::unique_ptr<Shader> horizontal = CreateShaderProgramOrNull(FindShader("ShadeBlurHorizontalPrePassShader"));
    std::unique_ptr<Shader> vertical = CreateShaderProgramOrNull(FindShader("ShadeBlurVerticalPrePassShader"));
    std::unique_ptr<Shader> apply = CreateShaderProgramOrNull(FindShader("ShadeApplyPrePassShader"));
    if (!downsample || !horizontal || !vertical || !apply)
    {
        // The frame is drawn unshaded rather than not at all (what did build goes with the unique_ptrs)
        fprintf(stderr, "shading shaders failed to build, so the shading is left out\n");
        return nullptr;
    }
    auto passes = std::make_unique<ShadePasses>();
    passes->Downsample = std::make_unique<PrePass>(std::move(downsample), 1, false);
    passes->Horizontal = std::make_unique<PrePass>(std::move(horizontal), 1, false);
    passes->Vertical = std::make_unique<PrePass>(std::move(vertical), 1, false);
    passes->Apply = std::make_unique<PrePass>(std::move(apply), 1, false);
    return passes;
}

std::unique_ptr<PrePass> ShadeEffect::BuildShadeLightsApplyPass()
{
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("ShadeApplyPrePassShader"), ScreenColors::None, {LIGHTS_DEFINE});
    if (!shader)
    {
        // The lights are shaded like the rest rather than the shading being left out
        fprintf(stderr, "shading shader for lights failed to build, so the lights are shaded too\n");
        return nullptr;
    }
    return std::make_unique<PrePass>(std::move(shader), 1, false);
}

}
