// Port of VideoFilterPipeline.kt: pre-passes in a fixed order, plus the 1x shader; UI thread, GL current.
#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "render/BloomEffect.h"
#include "render/Comp1xExpander.h"
#include "render/DepthOfFieldEffect.h"
#include "render/EffectPrograms.h"
#include "render/PassChain.h"
#include "render/PrePass.h"
#include "render/PresentFrame.h"
#include "render/Shader.h"
#include "render/ShadeEffect.h"
#include "render/ShaderLibrary.h"
#include "render/SunEffect.h"
#include "render/TiltShiftEffect.h"

namespace Frontend
{

// the textures the screen shader should draw and their size in texels, reused by every RenderPrePasses call
struct FilterOutput
{
    // only the top screen after Lua effects, and of that only what PassRegions says is read
    GLuint TextureId = 0;
    // the same size and layout with the bottom screen, which no Lua effect changes; TextureId itself without them
    GLuint BottomTextureId = 0;
    int Width = 0, Height = 0;
    // the screens (OVERLAY_SCREEN_* bits) that have no deband yet, so their draw takes GetDebandScreenShader()
    int ScreensToDeband = 0;
    // whether a Lua effect's passes ran for the frame
    bool HasLuaPasses = false;
    // an effect's programs are still built, so the frame is shown without it and drawn again on the next present
    bool IsEffectPending = false;

    void Set(GLuint textureId, int width, int height) { Set(textureId, width, height, textureId); }
    void Set(GLuint textureId, int width, int height, GLuint bottomTextureId, int screensToDeband = 0)
    {
        TextureId = textureId;
        BottomTextureId = bottomTextureId;
        ScreensToDeband = screensToDeband;
        Width = width;
        Height = height;
    }
};

class VideoFilterPipeline
{
public:
    // [effectPrograms] outlive the filter
    VideoFilterPipeline(const VideoFilter& filter, ScreenColors screenColors, EffectPrograms& effectPrograms);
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
    void BindHalvesAt1xCoordinates(int width, int height) { Comp1x.BindHalvesAt1xCoordinates(width, height); }
    // Whether a 1x frame looks right through the no-filter shader alone; Lua blur passes are the caller's check.
    bool CanDrawHalvesAt1x() const { return IsNoFilter && !Comp1x.HasHalvesAt1xShaderFailed(); }
    // the 1x shader with this pipeline's color correction, built on first use; null if it can't be (RenderPrePasses expands the frame then)
    const Shader* GetHalvesAt1xShader() { return Comp1x.GetHalvesAt1xShader(); }

    // Runs pre-passes then shade, sun, depth of field, bloom, tilt-shift; with [foldsDeband] the draws deband while no effect has passes.
    // [bottomDrawnPixels] is what the bottom screen's draw covers, 0 for none.
    const FilterOutput& RenderPrePasses(const FrameView& frame, bool isBottomScreenWide, const std::optional<TiltShift>& tiltShift,
        const std::optional<Bloom>& bloom, const std::optional<DepthOfField>& depthOfField, const std::optional<Shade>& shade,
        const std::optional<Sun>& sun, bool foldsDeband, long long bottomDrawnPixels);

private:
    std::unique_ptr<Shader> BuildDebandScreenShader();

    VideoFilter Filter;
    ScreenColors Colors;

    bool IsScreenShaderFallback = false;
    std::unique_ptr<Shader> ScreenShaderProgram;
    std::unique_ptr<PrePass> DebandPass;
    std::vector<std::unique_ptr<PrePass>> PrePasses;
    // The filter's passes write the shared targets unless one scales, which would make the two targets change size every frame.
    bool IsFilterOnSharedTargets = true;

    BuiltOnce<Shader> DebandScreenShader;

    // comp1x frames use the 1x shader for the no-filter case, else the expand pass; both are built on demand
    bool IsNoFilter = false;
    Comp1xExpander Comp1x;

    // the scripts' effects, whose programs are only built once one asks for them
    EffectPrograms& Programs;
    TiltShiftEffect TiltShiftPart;
    BloomEffect BloomPart;
    DepthOfFieldEffect DepthOfFieldPart;
    ShadeEffect ShadePart;
    SunEffect SunPart;

    FilterOutput Output;

    // the passes' running input, their quad and the GL state saved around them
    PassChain Chain;

    // the frame the pre-pass textures hold now, and what they were run with
    GLuint LastFrameTextureId = 0;
    melonDS::u64 LastFrameSequence = 0;
    int LastFrameWidth = 0, LastFrameHeight = 0;
    bool LastFrameBottomScreenWide = false;
    // The vignette goes with the camera's window, which also moves over the same frame
    std::optional<WideWindow> LastFrameWindow;
    std::optional<TiltShift> LastFrameTiltShift;
    std::optional<Bloom> LastFrameBloom;
    std::optional<DepthOfField> LastFrameDepthOfField;
    std::optional<Shade> LastFrameShade;
    std::optional<Sun> LastFrameSun;
    GLuint LastFrameDepthTexture = 0;
    bool LastFrameRanDeband = false;
    // EffectPrograms::FinishedBuilds then, as a program that got ready since can change what the same frame is drawn with
    int LastFrameFinishedBuilds = 0;
    GLuint LastOutputTextureId = 0, LastOutputBottomTextureId = 0;
    int LastOutputWidth = 0, LastOutputHeight = 0;
    // a frame presented again in another layout can show a bottom screen that the last one's passes left out
    bool LastOutputHasBottom = false;
    int LastOutputScreensToDeband = 0;
};

}
