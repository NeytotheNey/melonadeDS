// Port of VideoFilterPipeline.kt: pre-passes in a fixed order, plus the 1x shader; UI thread, GL current.
#pragma once

#include <memory>
#include <optional>
#include <vector>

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
    const Shader* GetDebandScreenShader();

    // The 1x shader's coordinate textures on units 1 and 2, remade on a new size; leaves unit 0 active.
    void BindHalvesAt1xCoordinates(int width, int height);
    // Whether a 1x frame looks right through the no-filter shader alone; Lua blur passes are the caller's check.
    bool CanDrawHalvesAt1x() const { return IsNoFilter && !(IsHalvesAt1xShaderBuilt && !HalvesAt1xShader); }
    // the 1x shader with this pipeline's color correction, built on first use; null if it can't be (RenderPrePasses expands the frame then)
    const Shader* GetHalvesAt1xShader();

    // Runs pre-passes then shade, sun, depth of field, bloom, tilt-shift in that order; frames without depth skip depth effects.
    const FilterOutput& RenderPrePasses(const FrameView& frame, bool isBottomScreenWide, const std::optional<TiltShift>& tiltShift,
        const std::optional<Bloom>& bloom, const std::optional<DepthOfField>& depthOfField, const std::optional<Shade>& shade,
        const std::optional<Sun>& sun, bool foldDeband = false);

private:
    // What the passes need of the frame: the top half's rows and the sun guard band.
    struct PassFrame
    {
        int TopScreenHeight = 0;
        MelonDSAndroid::FrameGuard Guard;
    };
    class PrePass;
    struct TiltShiftPasses;
    struct BloomPasses;
    struct DepthOfFieldPasses;
    struct ShadePasses;
    struct SunPasses;
    struct SunCamera;

    bool RenderDepthOfField(DepthOfFieldPasses& passes, const DepthOfField& depthOfField, const FrameView& frame, bool isBottomScreenWide);
    DepthOfFieldPasses* GetDepthOfFieldPasses();
    void RenderShade(ShadePasses& passes, const Shade& shade, const FrameView& frame, bool isBottomScreenWide, const Bloom* lights);
    ShadePasses* GetShadePasses();
    PrePass* GetShadeLightsApplyPass();
    void RenderSun(SunPasses& passes, const Sun& sun, const FrameView& frame, bool isBottomScreenWide, const Bloom* lights);
    SunPasses* GetSunPasses();
    PrePass* GetSunLightsApplyPass();

    bool RenderPass(PrePass& pass, int topScreenWidth, bool isBottomScreenWide, const std::optional<TiltShift>& tiltShift);
    void BeginPasses();
    void RenderBloom(BloomPasses* passes, PrePass* depthBright, int variant, const Bloom& bloom, const FrameView& frame,
        bool isBottomScreenWide);
    GLuint RenderGlow(BloomPasses& passes, PrePass* depthBright, const Bloom& bloom, const FrameView& frame, bool isBottomScreenWide);
    void LogBloomTarget();
    BloomPasses* GetBloomPasses();
    PrePass* GetDepthBrightPass(int variant);
    int PickCombineVariant(bool hasGlow, bool hasHaze, bool hasVignette);
    PrePass* GetCombinePass(int variant);
    GLuint ExpandHalvesAt1x(const FrameView& frame);
    PrePass* GetExpandPass();
    TiltShiftPasses* GetTiltShiftPasses();
    PrePass* GetTiltShiftColorPass();
    void CreateQuad();
    void SaveState();
    void RestoreState();

    VideoFilter Filter;
    bool ColorCorrection;

    bool IsScreenShaderFallback = false;
    std::unique_ptr<Shader> ScreenShaderProgram;
    std::unique_ptr<PrePass> DebandPass;
    std::vector<std::unique_ptr<PrePass>> PrePasses;

    std::unique_ptr<Shader> DebandScreenShader;
    bool IsDebandScreenShaderBuilt = false;

    bool IsNoFilter = false;
    std::unique_ptr<Shader> HalvesAt1xShader;
    bool IsHalvesAt1xShaderBuilt = false;
    std::unique_ptr<PrePass> ExpandPass;
    bool IsExpandPassBuilt = false;
    // the frame the expand pass's target holds, as a frame is presented more than once (and again and again while paused)
    GLuint ExpandedFrameTextureId = 0;
    melonDS::u64 ExpandedFrameSequence = 0;
    int ExpandedHalvesAt1x = 0, ExpandedHalfScaleAt1x = 1, ExpandedWidth = 0, ExpandedHeight = 0;
    GLuint CoordinateTextures[2] {};
    int CoordinatesWidth = 0, CoordinatesHeight = 0;
    // the 1x shader's coordinates, made once at the largest size asked for so a new size allocates only when it's bigger
    std::vector<melonDS::u16> Coordinates;

    std::unique_ptr<TiltShiftPasses> TiltShiftPassesBuilt;
    bool IsTiltShiftBuilt = false;
    std::unique_ptr<PrePass> TiltShiftColorPass;
    bool IsTiltShiftColorBuilt = false;
    // The same for a script's glow: bright and combine pass variants; failed targets are logged once.
    static constexpr int COMBINE_VARIANTS = 4;
    static constexpr int BRIGHT_VARIANTS = 4;
    std::unique_ptr<BloomPasses> BloomPassesBuilt;
    bool IsBloomBuilt = false;
    std::unique_ptr<PrePass> DepthBrightPasses[BRIGHT_VARIANTS];
    bool IsDepthBrightBuilt[BRIGHT_VARIANTS] {};
    std::unique_ptr<PrePass> CombinePasses[COMBINE_VARIANTS];
    bool IsCombineBuilt[COMBINE_VARIANTS] {};
    bool HasLoggedBloomTarget = false;
    // the same for a script's depth of field
    std::unique_ptr<DepthOfFieldPasses> DepthOfFieldPassesBuilt;
    bool IsDepthOfFieldBuilt = false;
    // the same for a script's shading; a target that can't be made is only logged once
    std::unique_ptr<ShadePasses> ShadePassesBuilt;
    bool IsShadeBuilt = false;
    bool HasLoggedShadeTarget = false;
    // its apply pass that leaves the lights that are on lit, for bloom's lights
    std::unique_ptr<PrePass> ShadeLightsApplyPass;
    bool IsShadeLightsApplyBuilt = false;
    // the same for a script's sun shadows, and the camera they're marched with, filled for each new frame
    std::unique_ptr<SunPasses> SunPassesBuilt;
    std::unique_ptr<SunCamera> SunCameraOfFrame;
    bool IsSunBuilt = false;
    bool HasLoggedSunTarget = false;
    // its apply pass that leaves the lights that are on lit, for bloom's lights
    std::unique_ptr<PrePass> SunLightsApplyPass;
    bool IsSunLightsApplyBuilt = false;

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
