// Port of Comp1xExpander.kt: GPU::Comp1x frames for a VideoFilterPipeline, the 1x shader or the expand pass and its cache; UI thread, GL current.
#pragma once

#include <memory>
#include <vector>

#include "render/PassChain.h"

namespace Frontend
{

class Comp1xExpander
{
public:
    explicit Comp1xExpander(ScreenColors screenColors);
    ~Comp1xExpander();
    Comp1xExpander(const Comp1xExpander&) = delete;
    Comp1xExpander& operator=(const Comp1xExpander&) = delete;

    // The 1x shader's coordinate textures on units 1 and 2, remade on a new size; leaves unit 0 active.
    void BindHalvesAt1xCoordinates(int width, int height);
    // whether the 1x shader was built and failed
    bool HasHalvesAt1xShaderFailed() const { return HalvesAt1xShader.HasFailed(); }
    // the 1x shader with the pipeline's color correction, built on first use; null if it can't be
    const Shader* GetHalvesAt1xShader() { return HalvesAt1xShader.Get(); }
    // [frame]'s 1x screens expanded into the full frame, or the frame's own texture on failure
    GLuint Expand(PassChain& chain, const FrameView& frame);
    // forgets the frame the expand pass's target holds, for no frame between games
    void ForgetFrame() { ExpandedFrameSequence = 0; }

private:
    std::unique_ptr<Shader> BuildHalvesAt1xShader();
    std::unique_ptr<PrePass> BuildExpandPass();

    ScreenColors Colors;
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
};

}
