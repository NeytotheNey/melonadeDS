// Port of VideoFilterPipeline.kt: pre-passes in a fixed order, plus the 1x shader; UI thread, GL current.
#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "render/PrePass.h"
#include "render/PresentFrame.h"
#include "render/Shader.h"
#include "render/ShaderLibrary.h"

namespace Frontend
{

// the texture the screen shader should draw and its size in texels, reused by every RenderPrePasses call
struct FilterOutput
{
    GLuint TextureId = 0;
    int Width = 0, Height = 0;

    void Set(GLuint textureId, int width, int height)
    {
        TextureId = textureId;
        Width = width;
        Height = height;
    }
};

class VideoFilterPipeline
{
public:
    VideoFilterPipeline(const VideoFilter& filter, bool colorCorrection);
    ~VideoFilterPipeline();
    VideoFilterPipeline(const VideoFilterPipeline&) = delete;
    VideoFilterPipeline& operator=(const VideoFilterPipeline&) = delete;

    // the filter's screen shader, the no-filter one if it didn't build (null only if that didn't either)
    const Shader* ScreenShader() const { return ScreenShaderProgram.get(); }

    // whether deband can run inside the screen shader instead of the pre-pass (both built and the DEBAND variant didn't fail)
    bool CanFoldDeband() const;
    // the screen shader with DEBAND defined, built the first time it's asked for; null if it can't be built (the pre-pass debands then)
    const Shader* GetDebandScreenShader() { return DebandScreenShader.Get(); }

    // The 1x shader's coordinate textures on units 1 and 2, remade on a new size; leaves unit 0 active.
    void BindHalvesAt1xCoordinates(int width, int height);
    // Whether a 1x frame looks right through the no-filter shader alone; Lua blur passes are the caller's check.
    bool CanDrawHalvesAt1x() const { return IsNoFilter && !HalvesAt1xShader.HasFailed(); }
    // the 1x shader with this pipeline's color correction, built on first use; null if it can't be (RenderPrePasses expands the frame then)
    const Shader* GetHalvesAt1xShader() { return HalvesAt1xShader.Get(); }

    // Runs pre-passes then shade, sun, depth of field, bloom, tilt-shift in that order; frames without depth skip depth effects.
    const FilterOutput& RenderPrePasses(const FrameView& frame, bool isBottomScreenWide, const std::optional<TiltShift>& tiltShift,
        const std::optional<Bloom>& bloom, const std::optional<DepthOfField>& depthOfField, const std::optional<Shade>& shade,
        const std::optional<Sun>& sun, bool foldDeband = false);

private:
    struct TiltShiftPasses;
    struct BloomPasses;
    struct DepthOfFieldPasses;
    struct ShadePasses;
    struct SunPasses;
    struct SunCamera;

    bool RenderDepthOfField(DepthOfFieldPasses& passes, const DepthOfField& depthOfField, const FrameView& frame, bool isBottomScreenWide);
    std::unique_ptr<DepthOfFieldPasses> BuildDepthOfFieldPasses();
    void RenderShade(ShadePasses& passes, const Shade& shade, const FrameView& frame, bool isBottomScreenWide, const Bloom* lights);
    std::unique_ptr<ShadePasses> BuildShadePasses();
    std::unique_ptr<PrePass> BuildShadeLightsApplyPass();
    void RenderSun(SunPasses& passes, const Sun& sun, const FrameView& frame, bool isBottomScreenWide, const Bloom* lights);
    std::unique_ptr<SunPasses> BuildSunPasses();
    std::unique_ptr<PrePass> BuildSunLightsApplyPass();

    bool RenderPass(PrePass& pass, int topScreenWidth, bool isBottomScreenWide, const std::optional<TiltShift>& tiltShift);
    void BeginPasses();
    void RenderBloom(BloomPasses* passes, PrePass* depthBright, int variant, const Bloom& bloom, const FrameView& frame,
        bool isBottomScreenWide);
    GLuint RenderGlow(BloomPasses& passes, PrePass* depthBright, const Bloom& bloom, const FrameView& frame, bool isBottomScreenWide);
    void LogBloomTarget();
    std::unique_ptr<BloomPasses> BuildBloomPasses();
    PrePass* GetDepthBrightPass(int variant);
    std::unique_ptr<PrePass> BuildDepthBrightPass(int variant);
    int PickCombineVariant(bool hasGlow, bool hasHaze, bool hasVignette);
    PrePass* GetCombinePass(int variant) { return CombinePasses[variant].Get(); }
    std::unique_ptr<PrePass> BuildCombinePass(int variant);
    GLuint ExpandHalvesAt1x(const FrameView& frame);
    std::unique_ptr<PrePass> BuildExpandPass();
    std::unique_ptr<TiltShiftPasses> BuildTiltShiftPasses();
    std::unique_ptr<PrePass> BuildTiltShiftColorPass();
    std::unique_ptr<Shader> BuildDebandScreenShader();
    std::unique_ptr<Shader> BuildHalvesAt1xShader();
    void CreateQuad();
    void SaveState();
    void RestoreState();

    VideoFilter Filter;
    bool ColorCorrection;

    bool IsScreenShaderFallback = false;
    std::unique_ptr<Shader> ScreenShaderProgram;
    std::unique_ptr<PrePass> DebandPass;
    std::vector<std::unique_ptr<PrePass>> PrePasses;

    BuiltOnce<Shader> DebandScreenShader;

    bool IsNoFilter = false;
    BuiltOnce<Shader> HalvesAt1xShader;
    BuiltOnce<PrePass> ExpandPass;
    // the frame the expand pass's target holds, as a frame is presented more than once (and again and again while paused)
    GLuint ExpandedFrameTextureId = 0;
    melonDS::u64 ExpandedFrameSequence = 0;
    int ExpandedHalvesAt1x = 0, ExpandedHalfScaleAt1x = 1, ExpandedWidth = 0, ExpandedHeight = 0;
    GLuint CoordinateTextures[2] {};
    int CoordinatesWidth = 0, CoordinatesHeight = 0;
    // the 1x shader's coordinates, made once at the largest size asked for so a new size allocates only when it's bigger
    std::vector<melonDS::u16> Coordinates;

    // built the first time a script asks for the blur, so that everyone else pays nothing for it; null if it can't be built
    BuiltOnce<TiltShiftPasses> TiltShiftPassesBuilt;
    // the same for a script that only asks for the color boost right now, which needs none of the above
    BuiltOnce<PrePass> TiltShiftColorPass;
    // The same for a script's glow: bright and combine pass variants; failed targets are logged once.
    static constexpr int COMBINE_VARIANTS = 4;
    static constexpr int BRIGHT_VARIANTS = 4;
    BuiltOnce<BloomPasses> BloomPassesBuilt;
    std::vector<BuiltOnce<PrePass>> DepthBrightPasses;
    std::vector<BuiltOnce<PrePass>> CombinePasses;
    bool HasLoggedBloomTarget = false;
    // the same for a script's depth of field
    BuiltOnce<DepthOfFieldPasses> DepthOfFieldPassesBuilt;
    // the same for a script's shading; a target that can't be made is only logged once
    BuiltOnce<ShadePasses> ShadePassesBuilt;
    bool HasLoggedShadeTarget = false;
    // its apply pass that leaves the lights that are on lit, for bloom's lights
    BuiltOnce<PrePass> ShadeLightsApplyPass;
    // the same for a script's sun shadows, and the camera they're marched with, filled for each new frame
    BuiltOnce<SunPasses> SunPassesBuilt;
    std::unique_ptr<SunCamera> SunCameraOfFrame;
    bool HasLoggedSunTarget = false;
    // its apply pass that leaves the lights that are on lit, for bloom's lights
    BuiltOnce<PrePass> SunLightsApplyPass;

    FilterOutput Output;

    GLuint QuadVao = 0, QuadVbo = 0;

    // the frame the pre-pass textures hold now, and what they were run with
    GLuint LastFrameTextureId = 0;
    melonDS::u64 LastFrameSequence = 0;
    int LastFrameWidth = 0, LastFrameHeight = 0;
    bool LastFrameBottomScreenWide = false;
    std::optional<TiltShift> LastFrameTiltShift;
    std::optional<Bloom> LastFrameBloom;
    std::optional<DepthOfField> LastFrameDepthOfField;
    std::optional<Shade> LastFrameShade;
    std::optional<Sun> LastFrameSun;
    GLuint LastFrameDepthTexture = 0;
    bool LastFrameRanDeband = false;
    GLuint LastOutputTextureId = 0;
    int LastOutputWidth = 0, LastOutputHeight = 0;

    GLint SavedViewport[4] {};
    GLint SavedDrawFramebuffer = 0, SavedReadFramebuffer = 0;
    bool SavedBlendEnabled = false;

    // the next pass's input while RenderPrePasses runs, and whether the state above is saved yet
    GLuint InputTexture = 0;
    int InputWidth = 0, InputHeight = 0;
    PassFrame InputFrame;
    bool IsStateSaved = false;
};

}
