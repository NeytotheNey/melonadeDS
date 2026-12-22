#include "render/VideoFilterPipeline.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Frontend
{

namespace
{

const char* DEBAND_DEFINE = "DEBAND";

}

struct VideoFilterPipeline::TiltShiftPasses
{
    std::unique_ptr<PrePass> Horizontal, Vertical;
};

VideoFilterPipeline::VideoFilterPipeline(const VideoFilter& filter, bool colorCorrection)
    : Filter(filter), ColorCorrection(colorCorrection),
      DebandScreenShader([this] { return BuildDebandScreenShader(); }),
      HalvesAt1xShader([this] { return BuildHalvesAt1xShader(); }),
      ExpandPass([this] { return BuildExpandPass(); }),
      TiltShiftPassesBuilt([this] { return BuildTiltShiftPasses(); }),
      TiltShiftColorPass([this] { return BuildTiltShiftColorPass(); })
{
    // A pre-pass that fails to build is left out, so the screen shader gets its input instead
    ScreenShaderProgram = CreateScreenShaderProgram(filter.ScreenShader, colorCorrection, IsScreenShaderFallback);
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
}

VideoFilterPipeline::~VideoFilterPipeline()
{
    if (CoordinateTextures[0])
        glDeleteTextures(2, CoordinateTextures);
    // the shaders and passes delete their own
}

bool VideoFilterPipeline::CanFoldDeband() const
{
    return DebandPass && Filter.CanFoldDeband && !IsScreenShaderFallback && !DebandScreenShader.HasFailed();
}

std::unique_ptr<Shader> VideoFilterPipeline::BuildDebandScreenShader()
{
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(Filter.ScreenShader, ColorCorrection, {DEBAND_DEFINE});
    if (!shader)
        fprintf(stderr, "the deband screen shader failed to build, so deband stays a pre-pass\n");
    return shader;
}

void VideoFilterPipeline::BindHalvesAt1xCoordinates(int width, int height)
{
    if (!CoordinateTextures[0])
        glGenTextures(2, CoordinateTextures);
    bool isResized = width != CoordinatesWidth || height != CoordinatesHeight;
    GLint savedAlignment = 4;
    if (isResized)
    {
        size_t count = (size_t)std::max({width, height, 1});
        if (Coordinates.size() < count)
        {
            Coordinates.resize(count);
            for (size_t i = 0; i < count; i++)
                Coordinates[i] = (melonDS::u16)i;
        }
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &savedAlignment);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    }
    for (int axis = 0; axis < 2; axis++)
    {
        glActiveTexture(GL_TEXTURE1 + axis);
        glBindTexture(GL_TEXTURE_2D, CoordinateTextures[axis]);
        if (isResized)
        {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, axis == 0 ? width : 1, axis == 0 ? 1 : height, 0, GL_RED_INTEGER, GL_UNSIGNED_SHORT,
                Coordinates.data());
        }
    }
    if (isResized)
    {
        glPixelStorei(GL_UNPACK_ALIGNMENT, savedAlignment);
        CoordinatesWidth = width;
        CoordinatesHeight = height;
    }
    glActiveTexture(GL_TEXTURE0);
}

std::unique_ptr<Shader> VideoFilterPipeline::BuildHalvesAt1xShader()
{
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("NoFilterHalvesAt1xShader"), ColorCorrection);
    if (!shader)
        fprintf(stderr, "the 1x screen shader failed to build\n");
    return shader;
}

std::unique_ptr<PrePass> VideoFilterPipeline::BuildExpandPass()
{
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("ExpandHalvesAt1xPrePassShader"));
    if (!shader)
    {
        fprintf(stderr, "the 1x expand shader failed to build\n");
        return nullptr;
    }
    return std::make_unique<PrePass>(std::move(shader), 1, false);
}

GLuint VideoFilterPipeline::ExpandHalvesAt1x(const FrameView& frame)
{
    int width = frame.Width;
    int height = frame.Height;
    PrePass* pass = ExpandPass.Get();
    if (!pass || width <= 0 || height <= 0)
        return frame.Texture;

    bool isExpanded = frame.Sequence != 0 && frame.Sequence == ExpandedFrameSequence && frame.Texture == ExpandedFrameTextureId
        && frame.HalvesAt1x == ExpandedHalvesAt1x && frame.HalfScale == ExpandedHalfScaleAt1x && width == ExpandedWidth && height == ExpandedHeight;
    if (isExpanded)
        return pass->Texture;

    Chain.SaveState();
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
    Chain.BindQuad();
    bool isReady = pass->PrepareTarget(width, height);
    if (isReady)
    {
        glViewport(0, 0, width, height);
        pass->Render(frame.Texture, width, height, frame.TopWidth, PassFrame {frame.TopScreenHeight(), frame.TopGuard}, false,
            [&](const Shader& shader) { shader.SetHalvesAt1x(frame.HalvesAt1x, frame.Scale, frame.HalfScale); });
    }
    Chain.RestoreState();

    if (!isReady)
    {
        ExpandedFrameSequence = 0;
        return frame.Texture;
    }
    ExpandedFrameTextureId = frame.Texture;
    ExpandedFrameSequence = frame.Sequence;
    ExpandedHalvesAt1x = frame.HalvesAt1x;
    ExpandedHalfScaleAt1x = frame.HalfScale;
    ExpandedWidth = width;
    ExpandedHeight = height;
    return pass->Texture;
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
        ExpandedFrameSequence = 0;
        DepthOfFieldPart.MarkFocusStale();
        return Output;
    }

    // A 1x frame becomes the full frame first, then goes through the passes as a full frame would.
    GLuint frameTextureId = frame.HalvesAt1x != 0 ? ExpandHalvesAt1x(frame) : frame.Texture;
    Output.Set(frameTextureId, frame.Width, frame.Height);

    // Without a blur, or if its passes can't be built, only the color boost is left to apply, in one pass
    TiltShiftPasses* tiltShiftPasses = tiltShift && tiltShift->HasBlur() ? TiltShiftPassesBuilt.Get() : nullptr;
    PrePass* tiltShiftColorPass = tiltShift && !tiltShiftPasses && tiltShift->HasColorBoost() ? TiltShiftColorPass.Get() : nullptr;
    // Without a glow only haze and vignette remain; haze, 3D-only glow and lights need the frame's depth.
    bool hasDepth = frame.DepthTexture != 0;
    BloomEffect::BloomPasses* bloomPasses = bloom && bloom->HasBloom() ? BloomPart.GetPasses() : nullptr;
    int combineVariant = bloom ? BloomPart.PickCombineVariant(bloomPasses != nullptr, bloom->HasHaze() && hasDepth, bloom->HasVignette()) : BloomEffect::NO_COMBINE;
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
        && appliedSun == LastFrameSun && depthTexture == LastFrameDepthTexture && runsDeband == LastFrameRanDeband;
    if (isSameFrame)
    {
        Output.Set(LastOutputTextureId, LastOutputWidth, LastOutputHeight);
        return Output;
    }

    // The width can't tell, since widescreen makes the frame wider without upscaling it
    bool isUpscaled = height > frame.FrameHeight();
    Chain.InputTexture = frameTextureId;
    Chain.InputWidth = width;
    Chain.InputHeight = height;
    Chain.InputFrame = {frame.TopScreenHeight(), frame.TopGuard};
    Chain.IsStateSaved = false;
    bool isComplete = true;
    if (runsDeband)
        isComplete = Chain.RenderPass(*DebandPass, frame.TopWidth, isBottomScreenWide, std::nullopt);
    for (const std::unique_ptr<PrePass>& pass : PrePasses)
    {
        if (!isComplete)
            break;
        if (pass->NativeResolutionOnly && isUpscaled)
            continue;
        if (!Chain.RenderPass(*pass, frame.TopWidth, isBottomScreenWide, std::nullopt))
        {
            isComplete = false;
            break;
        }
    }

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
        isComplete = Chain.RenderPass(*tiltShiftPasses->Horizontal, frame.TopWidth, isBottomScreenWide, appliedTiltShift)
            && Chain.RenderPass(*tiltShiftPasses->Vertical, frame.TopWidth, isBottomScreenWide, appliedTiltShift);
    }
    else if (isComplete && tiltShiftColorPass)
        isComplete = Chain.RenderPass(*tiltShiftColorPass, frame.TopWidth, isBottomScreenWide, appliedTiltShift);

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
    LastFrameTiltShift = appliedTiltShift;
    LastFrameBloom = appliedBloom;
    LastFrameDepthOfField = appliedDepthOfField;
    LastFrameShade = appliedShade;
    LastFrameSun = appliedSun;
    LastFrameDepthTexture = depthTexture;
    LastFrameRanDeband = runsDeband;
    LastOutputTextureId = Chain.InputTexture;
    LastOutputWidth = Chain.InputWidth;
    LastOutputHeight = Chain.InputHeight;
    Output.Set(Chain.InputTexture, Chain.InputWidth, Chain.InputHeight);
    return Output;
}

std::unique_ptr<VideoFilterPipeline::TiltShiftPasses> VideoFilterPipeline::BuildTiltShiftPasses()
{
    std::unique_ptr<Shader> horizontal = CreateShaderProgramOrNull(FindShader("TiltShiftHorizontalPrePassShader"));
    std::unique_ptr<Shader> vertical = CreateShaderProgramOrNull(FindShader("TiltShiftVerticalPrePassShader"));
    if (!horizontal || !vertical)
    {
        // The frame is drawn without the blur rather than not at all (what did build goes with the unique_ptrs)
        fprintf(stderr, "tilt-shift shaders failed to build, so the blur is left out\n");
        return nullptr;
    }
    auto passes = std::make_unique<TiltShiftPasses>();
    passes->Horizontal = std::make_unique<PrePass>(std::move(horizontal), 1, false);
    passes->Vertical = std::make_unique<PrePass>(std::move(vertical), 1, false);
    return passes;
}

std::unique_ptr<PrePass> VideoFilterPipeline::BuildTiltShiftColorPass()
{
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("TiltShiftColorPrePassShader"));
    if (!shader)
    {
        fprintf(stderr, "tilt-shift color shader failed to build, so the color boost is left out\n");
        return nullptr;
    }
    return std::make_unique<PrePass>(std::move(shader), 1, false);
}

}
