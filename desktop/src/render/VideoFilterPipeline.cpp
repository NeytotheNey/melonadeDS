#include "render/VideoFilterPipeline.h"

#include <algorithm>
#include <cstdio>

namespace Frontend
{

namespace
{

const char* DEBAND_DEFINE = "DEBAND";

}

VideoFilterPipeline::VideoFilterPipeline(const VideoFilter& filter, ScreenColors screenColors)
    : Filter(filter), Colors(screenColors),
      DebandScreenShader([this] { return BuildDebandScreenShader(); }),
      Comp1x(screenColors)
{
    // A pre-pass that fails to build is left out, so the screen shader gets its input instead
    ScreenShaderProgram = CreateScreenShaderProgram(filter.ScreenShader, screenColors, IsScreenShaderFallback);
    if (filter.Deband)
    {
        if (std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("DebandPrePassShader")))
            DebandPass = std::make_unique<PrePass>(std::move(shader), 1, false);
    }
    for (const FilterPrePass& prePass : filter.PrePasses)
    {
        if (std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(prePass.Source))
            PrePasses.push_back(std::make_unique<PrePass>(std::move(shader), prePass.Scale, prePass.NativeResolutionOnly));
    }
    IsNoFilter = filter.ScreenShader == FindShader("NoFilterShader") && !DebandPass && PrePasses.empty();
    IsFilterOnSharedTargets = std::all_of(PrePasses.begin(), PrePasses.end(), [](const std::unique_ptr<PrePass>& pass) { return pass->Scale == 1; });
}

// the shaders, passes and textures delete their own
VideoFilterPipeline::~VideoFilterPipeline() = default;

bool VideoFilterPipeline::CanFoldDeband() const
{
    return DebandPass && Filter.CanFoldDeband && !IsScreenShaderFallback && !DebandScreenShader.HasFailed();
}

std::unique_ptr<Shader> VideoFilterPipeline::BuildDebandScreenShader()
{
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(Filter.ScreenShader, Colors, {DEBAND_DEFINE});
    if (!shader)
        fprintf(stderr, "the deband screen shader failed to build, so deband stays a pre-pass\n");
    return shader;
}

const FilterOutput& VideoFilterPipeline::RenderPrePasses(const FrameView& frame, bool isBottomScreenWide, const std::optional<TiltShift>& tiltShift,
    const std::optional<Bloom>& bloom, const std::optional<DepthOfField>& depthOfField, const std::optional<Shade>& shade,
    const std::optional<Sun>& sun, bool foldDeband)
{
    Output.Set(frame.Texture, frame.Width, frame.Height);

    if (!frame.IsValid())
    {
        // Cleared on no frame between games, since a new game restarts the frame sequence and can reuse texture names
        LastFrameSequence = 0;
        Comp1x.ForgetFrame();
        DepthOfFieldPart.MarkFocusStale();
        return Output;
    }

    // A 1x frame becomes the full frame first, then goes through the passes as a full frame would.
    GLuint frameTextureId = frame.HalvesAt1x != 0 ? Comp1x.Expand(Chain, frame) : frame.Texture;
    Output.Set(frameTextureId, frame.Width, frame.Height);

    // Without a blur, or if its passes can't be built, only the color boost is left to apply, in one pass
    TiltShiftEffect::TiltShiftPasses* tiltShiftPasses = tiltShift && tiltShift->HasBlur() ? TiltShiftPart.GetPasses() : nullptr;
    PrePass* tiltShiftColorPass = tiltShift && !tiltShiftPasses && tiltShift->HasColorBoost() ? TiltShiftPart.GetColorPass() : nullptr;
    // Without a glow only haze and vignette remain; haze, 3D-only glow and lights need the frame's depth.
    bool hasDepth = frame.DepthTexture != 0;
    BloomEffect::BloomPasses* bloomPasses = bloom && bloom->HasBloom() ? BloomPart.GetPasses() : nullptr;
    bool hasGlow = bloomPasses && !bloom->IsGlowHeld(frame.DepthPending);
    int combineVariant = bloom ? BloomPart.PickCombineVariant(hasGlow, bloom->HasHaze() && hasDepth, bloom->HasVignette()) : BloomEffect::NO_COMBINE;
    BloomEffect::BloomPasses* glowPasses = combineVariant != BloomEffect::NO_COMBINE && (combineVariant & BloomEffect::COMBINE_GLOW) ? bloomPasses : nullptr;
    int brightVariant = bloom && glowPasses && hasDepth ? (bloom->OnlyThreeD ? BloomEffect::BRIGHT_ONLY_3D : 0) | (bloom->HasLights() ? BloomEffect::BRIGHT_LIGHTS : 0) : 0;
    PrePass* depthBrightPass = brightVariant ? BloomPart.GetDepthBrightPass(brightVariant) : nullptr;
    // While the glow takes the lights, the shading and the sun shadows leave the ones that are on lit
    const Bloom* lights = bloom && glowPasses && bloom->HasLights() && hasDepth ? &*bloom : nullptr;
    bool usesHaze = combineVariant != BloomEffect::NO_COMBINE && (combineVariant & BloomEffect::COMBINE_HAZE);
    DepthOfFieldEffect::DepthOfFieldPasses* depthOfFieldPasses = depthOfField && !depthOfField->IsOff() && hasDepth ? DepthOfFieldPart.GetPasses() : nullptr;
    if (!depthOfFieldPasses)
        DepthOfFieldPart.MarkFocusStale();
    ShadeEffect::ShadePasses* shadePasses = shade && !shade->IsOff() && hasDepth ? ShadePart.GetPasses() : nullptr;
    // Without a camera (Compute, Software, W-buffered or orthographic scenes) there's nothing to march with
    SunEffect::SunPasses* sunPasses = sun && !sun->IsOff() && hasDepth && frame.DepthCameraValid ? SunPart.GetPasses() : nullptr;
    bool runsDeband = DebandPass && !foldDeband;
    bool hasLuaPasses = tiltShiftPasses || tiltShiftColorPass || combineVariant != BloomEffect::NO_COMBINE || depthOfFieldPasses || shadePasses || sunPasses;
    if (!runsDeband && PrePasses.empty() && !hasLuaPasses)
        return Output;

    int width = frame.Width;
    int height = frame.Height;
    if (width <= 0 || height <= 0)
        return Output;

    std::optional<TiltShift> appliedTiltShift = tiltShiftPasses || tiltShiftColorPass ? tiltShift : std::nullopt;
    std::optional<Bloom> appliedBloom = combineVariant != BloomEffect::NO_COMBINE ? bloom : std::nullopt;
    std::optional<DepthOfField> appliedDepthOfField = depthOfFieldPasses ? depthOfField : std::nullopt;
    std::optional<Shade> appliedShade = shadePasses ? shade : std::nullopt;
    std::optional<Sun> appliedSun = sunPasses ? sun : std::nullopt;
    GLuint depthTexture = depthOfFieldPasses || depthBrightPass || usesHaze || shadePasses || sunPasses ? frame.DepthTexture : 0;
    bool isSameFrame = frame.Sequence != 0 && frame.Sequence == LastFrameSequence && frame.Texture == LastFrameTextureId && width == LastFrameWidth
        && height == LastFrameHeight && isBottomScreenWide == LastFrameBottomScreenWide && appliedTiltShift == LastFrameTiltShift
        && appliedBloom == LastFrameBloom && appliedDepthOfField == LastFrameDepthOfField && appliedShade == LastFrameShade
        && appliedSun == LastFrameSun && depthTexture == LastFrameDepthTexture && runsDeband == LastFrameRanDeband
        && frame.ShownGuard() == LastFrameGuard && (!appliedBloom || !appliedBloom->HasVignette() || frame.Window == LastFrameWindow);
    if (isSameFrame)
    {
        Output.Set(LastOutputTextureId, LastOutputWidth, LastOutputHeight, LastOutputBottomTextureId);
        return Output;
    }

    // The width can't tell, since widescreen makes the frame wider without upscaling it
    bool isUpscaled = height > frame.FrameHeight();
    Chain.InputTexture = frameTextureId;
    Chain.InputWidth = width;
    Chain.InputHeight = height;
    Chain.InputFrame = {frame.TopScreenHeight(), frame.FrameHeight(), frame.NativeGuard()};
    Chain.IsStateSaved = false;
    Chain.BottomTexture = 0;
    PassRegions& regions = Chain.Regions;
    // The glow, which blurs in DS pixels, and the tilt-shift read far around what they draw
    bool isTopScreenWhole = glowPasses || tiltShiftPasses || tiltShiftColorPass;
    float blurRadius = appliedDepthOfField ? appliedDepthOfField->AppliedRadius() : 0.f;
    // A filter that scales (MMPX) has targets of its own size and draws them whole
    bool isFilterCropped = hasLuaPasses && IsFilterOnSharedTargets;
    if (isFilterCropped)
        regions.Update(frame, width, height, isBottomScreenWide, isTopScreenWhole, blurRadius, (int)PrePasses.size());
    const PassRegion* filterTop = isFilterCropped ? &regions.FilterTop : nullptr;
    const PassRegion* filterBottom = isFilterCropped ? &regions.FilterBottom : nullptr;
    bool isComplete = true;
    if (runsDeband)
        isComplete = Chain.RenderPass(*DebandPass, frame.TopWidth, isBottomScreenWide, std::nullopt, IsFilterOnSharedTargets, filterTop, filterBottom);
    for (const std::unique_ptr<PrePass>& pass : PrePasses)
    {
        if (!isComplete)
            break;
        if (pass->NativeResolutionOnly && isUpscaled)
            continue;
        if (!Chain.RenderPass(*pass, frame.TopWidth, isBottomScreenWide, std::nullopt, IsFilterOnSharedTargets, filterTop, filterBottom))
        {
            isComplete = false;
            break;
        }
    }
    if (hasLuaPasses && !isFilterCropped)
        regions.Update(frame, Chain.InputWidth, Chain.InputHeight, isBottomScreenWide, isTopScreenWhole, blurRadius, 0);
    Chain.BottomTexture = Chain.InputTexture;

    if (isComplete && shadePasses && appliedShade)
        ShadePart.Render(Chain, *shadePasses, *appliedShade, frame, isBottomScreenWide, lights);
    if (isComplete && sunPasses && appliedSun)
        SunPart.Render(Chain, *sunPasses, *appliedSun, frame, isBottomScreenWide, lights);
    if (isComplete && depthOfFieldPasses && appliedDepthOfField)
        isComplete = DepthOfFieldPart.Render(Chain, *depthOfFieldPasses, *appliedDepthOfField, frame, isBottomScreenWide);
    if (isComplete && appliedBloom)
        BloomPart.Render(Chain, glowPasses, depthBrightPass, combineVariant, *appliedBloom, frame, isBottomScreenWide);
    if (isComplete && tiltShiftPasses)
    {
        isComplete = Chain.RenderPass(*tiltShiftPasses->Horizontal, frame.TopWidth, isBottomScreenWide, appliedTiltShift, true, &regions.Output)
            && Chain.RenderPass(*tiltShiftPasses->Vertical, frame.TopWidth, isBottomScreenWide, appliedTiltShift, true, &regions.Output);
    }
    else if (isComplete && tiltShiftColorPass)
        isComplete = Chain.RenderPass(*tiltShiftColorPass, frame.TopWidth, isBottomScreenWide, appliedTiltShift, true, &regions.Output);

    if (Chain.IsStateSaved)
        Chain.RestoreState();

    if (!isComplete)
    {
        // Draw the frame without the pre-passes rather than nothing
        LastFrameSequence = 0;
        return Output;
    }

    LastFrameTextureId = frame.Texture;
    LastFrameSequence = frame.Sequence;
    LastFrameWidth = width;
    LastFrameHeight = height;
    LastFrameBottomScreenWide = isBottomScreenWide;
    LastFrameGuard = frame.ShownGuard();
    LastFrameWindow = frame.Window;
    LastFrameTiltShift = appliedTiltShift;
    LastFrameBloom = appliedBloom;
    LastFrameDepthOfField = appliedDepthOfField;
    LastFrameShade = appliedShade;
    LastFrameSun = appliedSun;
    LastFrameDepthTexture = depthTexture;
    LastFrameRanDeband = runsDeband;
    LastOutputTextureId = Chain.InputTexture;
    LastOutputBottomTextureId = Chain.BottomTexture;
    LastOutputWidth = Chain.InputWidth;
    LastOutputHeight = Chain.InputHeight;
    Output.Set(Chain.InputTexture, Chain.InputWidth, Chain.InputHeight, Chain.BottomTexture);
    return Output;
}

}
