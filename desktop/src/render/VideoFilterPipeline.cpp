#include "render/VideoFilterPipeline.h"

#include <algorithm>
#include <cstdio>

#include "render/DebandFold.h"

namespace Frontend
{

namespace
{

const char* DEBAND_DEFINE = "DEBAND";

}

VideoFilterPipeline::VideoFilterPipeline(const VideoFilter& filter, ScreenColors screenColors, EffectPrograms& effectPrograms)
    : Filter(filter), Colors(screenColors),
      DebandScreenShader([this] { return BuildDebandScreenShader(); }),
      Comp1x(screenColors),
      Programs(effectPrograms), TiltShiftPart(effectPrograms), BloomPart(effectPrograms), DepthOfFieldPart(effectPrograms), ShadePart(effectPrograms),
      SunPart(effectPrograms)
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
    const std::optional<Sun>& sun, bool foldsDeband, long long bottomDrawnPixels)
{
    Output.Set(frame.Texture, frame.Width, frame.Height);
    Output.IsEffectPending = false;
    Output.HasLuaPasses = false;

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

    // Everything the frame wants is asked for here, before the same frame is told below; what's still built is left out
    Programs.IsPending = false;
    const TiltShiftChoice tiltShiftChoice = PickTiltShiftPasses(tiltShift, Programs);
    TiltShiftEffect::TiltShiftPasses* tiltShiftPasses = tiltShiftChoice == TiltShiftChoice::Blur ? TiltShiftPart.GetPasses() : nullptr;
    PrePass* tiltShiftColorPass = tiltShiftChoice == TiltShiftChoice::Color ? TiltShiftPart.GetColorPass() : nullptr;
    const bool hasDepth = frame.DepthTexture != 0;
    BloomChoice& bloomChoice = BloomPart.Choice;
    bloomChoice.Pick(bloom, hasDepth, frame.DepthPending);
    DepthOfFieldEffect::DepthOfFieldPasses* depthOfFieldPasses = depthOfField && !depthOfField->IsOff() && hasDepth ? DepthOfFieldPart.GetPasses() : nullptr;
    if (!depthOfFieldPasses)
        DepthOfFieldPart.MarkFocusStale();
    // The combine pass has the haze until this is built, so it never goes out
    const bool isHazeInBlur = depthOfFieldPasses && PickHazeInBlur(bloom, bloomChoice, Programs);
    ShadePart.Choice.Pick(shade && !shade->IsOff() && hasDepth, bloomChoice.HasLights());
    ShadeEffect::ShadePasses* shadePasses = ShadePart.Choice.IsShown() ? ShadePart.GetPasses() : nullptr;
    // Without a camera (Compute, Software, W-buffered or orthographic scenes) there's nothing to march with
    SunPart.Choice.Pick(sun && !sun->IsOff() && hasDepth && frame.DepthCameraValid, bloomChoice.HasLights());
    SunEffect::SunPasses* sunPasses = SunPart.Choice.IsShown() ? SunPart.GetPasses() : nullptr;
    Output.IsEffectPending = Programs.IsPending;
    bool hasLuaPasses = tiltShiftPasses || tiltShiftColorPass || bloomChoice.Combine() != NO_COMBINE || depthOfFieldPasses || shadePasses || sunPasses;
    Output.HasLuaPasses = hasLuaPasses;
    if (foldsDeband)
        Output.ScreensToDeband = OVERLAY_SCREEN_TOP | OVERLAY_SCREEN_BOTTOM;
    // The effects' passes read the top screen debanded, also while the draw would deband it without them
    bool runsDeband = DebandPass && (hasLuaPasses || !foldsDeband);
    if (!runsDeband && PrePasses.empty() && !hasLuaPasses)
        return Output;

    int width = frame.Width;
    int height = frame.Height;
    if (width <= 0 || height <= 0)
        return Output;

    std::optional<TiltShift> appliedTiltShift = tiltShiftPasses || tiltShiftColorPass ? tiltShift : std::nullopt;
    std::optional<Bloom> appliedBloom = bloomChoice.Combine() != NO_COMBINE ? bloom : std::nullopt;
    std::optional<DepthOfField> appliedDepthOfField = depthOfFieldPasses ? depthOfField : std::nullopt;
    std::optional<Shade> appliedShade = shadePasses ? shade : std::nullopt;
    std::optional<Sun> appliedSun = sunPasses ? sun : std::nullopt;
    bool usesDepth = depthOfFieldPasses || bloomChoice.Bright() != 0 || bloomChoice.HasHaze() || shadePasses || sunPasses;
    GLuint depthTexture = usesDepth ? frame.DepthTexture : 0;
    // No effect changes the bottom screen, so its draw can deband the frame's own texels; asked after the regions' update
    auto isBottomDebandLeft = [&] { return LeavesBottomDeband(foldsDeband, bottomDrawnPixels, Chain.Regions.FilterBottom.Texels()); };
    bool isSameFrame = frame.Sequence != 0 && frame.Sequence == LastFrameSequence && frame.Texture == LastFrameTextureId && width == LastFrameWidth
        && height == LastFrameHeight && isBottomScreenWide == LastFrameBottomScreenWide && appliedTiltShift == LastFrameTiltShift
        && appliedBloom == LastFrameBloom && appliedDepthOfField == LastFrameDepthOfField && appliedShade == LastFrameShade
        && appliedSun == LastFrameSun && depthTexture == LastFrameDepthTexture && Programs.FinishedBuilds() == LastFrameFinishedBuilds
        && runsDeband == LastFrameRanDeband && (bottomDrawnPixels == 0 || LastOutputHasBottom)
        && (!hasLuaPasses || (Chain.Regions.Covers(frame) && isBottomDebandLeft() == (LastOutputScreensToDeband != 0)))
        && (!appliedBloom || !appliedBloom->HasVignette() || frame.Window == LastFrameWindow);
    if (isSameFrame)
    {
        Output.Set(LastOutputTextureId, LastOutputWidth, LastOutputHeight, LastOutputBottomTextureId, LastOutputScreensToDeband);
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
    bool isTopScreenWhole = bloomChoice.HasGlow() || tiltShiftPasses || tiltShiftColorPass;
    float blurRadius = appliedDepthOfField ? appliedDepthOfField->AppliedRadius() : 0.f;
    // A filter that scales (MMPX) has targets of its own size and draws them whole
    bool isFilterCropped = hasLuaPasses && IsFilterOnSharedTargets;
    if (isFilterCropped)
        regions.Update(frame, width, height, isBottomScreenWide, isTopScreenWhole, blurRadius, (int)PrePasses.size());
    const PassRegion* filterTop = isFilterCropped ? &regions.FilterTop : nullptr;
    const bool isBottomDrawn = bottomDrawnPixels > 0;
    const bool leavesBottom = isFilterCropped && isBottomDebandLeft();
    const PassRegion* filterBottom = isFilterCropped && isBottomDrawn && !leavesBottom ? &regions.FilterBottom : nullptr;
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
    Chain.BottomTexture = leavesBottom ? frameTextureId : Chain.InputTexture;

    if (isComplete && shadePasses && appliedShade)
        ShadePart.Render(Chain, *shadePasses, *appliedShade, frame, isBottomScreenWide, bloom);
    if (isComplete && sunPasses && appliedSun)
        SunPart.Render(Chain, *sunPasses, *appliedSun, frame, isBottomScreenWide, bloom);
    if (isComplete && depthOfFieldPasses && appliedDepthOfField)
        isComplete = DepthOfFieldPart.Render(Chain, *depthOfFieldPasses, *appliedDepthOfField, frame, isBottomScreenWide, isHazeInBlur ? &*bloom : nullptr);
    if (isComplete && appliedBloom && !isHazeInBlur)
        BloomPart.Render(Chain, *appliedBloom, frame, isBottomScreenWide);
    if (isComplete && tiltShiftPasses)
    {
        isComplete = Chain.RenderPass(tiltShiftPasses->Horizontal, frame.TopWidth, isBottomScreenWide, appliedTiltShift, true, &regions.Output)
            && Chain.RenderPass(tiltShiftPasses->Vertical, frame.TopWidth, isBottomScreenWide, appliedTiltShift, true, &regions.Output);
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
    LastFrameWindow = frame.Window;
    LastFrameTiltShift = appliedTiltShift;
    LastFrameBloom = appliedBloom;
    LastFrameDepthOfField = appliedDepthOfField;
    LastFrameShade = appliedShade;
    LastFrameSun = appliedSun;
    LastFrameDepthTexture = depthTexture;
    LastFrameRanDeband = runsDeband;
    LastFrameFinishedBuilds = Programs.FinishedBuilds();
    LastOutputTextureId = Chain.InputTexture;
    LastOutputBottomTextureId = Chain.BottomTexture;
    LastOutputWidth = Chain.InputWidth;
    LastOutputHeight = Chain.InputHeight;
    LastOutputHasBottom = !isFilterCropped || isBottomDrawn;
    LastOutputScreensToDeband = leavesBottom ? OVERLAY_SCREEN_BOTTOM : 0;
    Output.Set(Chain.InputTexture, Chain.InputWidth, Chain.InputHeight, Chain.BottomTexture, LastOutputScreensToDeband);
    return Output;
}

}
