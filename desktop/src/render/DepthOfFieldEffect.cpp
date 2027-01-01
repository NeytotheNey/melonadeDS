#include "render/DepthOfFieldEffect.h"

#include <algorithm>
#include <cstdio>

namespace Frontend
{

void DepthOfFieldEffect::MarkFocusStale()
{
    if (DepthOfFieldPasses* passes = Passes.Value())
        passes->NeedsFocusClear = true;
}

// Depth-of-field blur through [passes]; only for new frames so a redrawn frame does not age a hold.
bool DepthOfFieldEffect::Render(PassChain& chain, DepthOfFieldPasses& passes, const DepthOfField& scriptDepthOfField, const FrameView& frame,
    bool isBottomScreenWide, const Bloom* haze)
{
    // A script's focus depth wins over the frame's focus on the focus textures, and with neither the focus pass looks at the point
    DepthOfField depthOfField = scriptDepthOfField;
    if (depthOfField.FocusDepth < 0.f)
        depthOfField.FocusDepth = frame.DepthFocus;
    // The projection's depth terms for the Z-buffer's view distances (P10, P11, P14, P15), which the frame has whenever it has depth
    const float depthProjection[4] = {frame.DepthProjection[10], frame.DepthProjection[11], frame.DepthProjection[14], frame.DepthProjection[15]};
    chain.BeginPasses();
    // The vertical pass reads the horizontal one's target, so it writes another shared one
    PassTarget& horizontalTarget = chain.NextTarget();
    PassTarget& verticalTarget = chain.TargetAfter(horizontalTarget);
    bool isReady = passes.FocusTargets[0].Prepare(1, 1) && passes.FocusTargets[1].Prepare(1, 1)
        && horizontalTarget.Prepare(chain.InputWidth, chain.InputHeight) && verticalTarget.Prepare(chain.InputWidth, chain.InputHeight)
        && passes.Radius.PrepareTarget(chain.InputWidth, chain.InputHeight);
    if (!isReady)
        return false;
    if (passes.NeedsFocusClear)
    {
        // No focus (RGB 0) and a hold that's run out (A 1), so the first frame takes whatever is at the point
        passes.FocusTargets[0].Clear(0.f, 0.f, 0.f, 1.f);
        passes.FocusTargets[1].Clear(0.f, 0.f, 0.f, 1.f);
        passes.NeedsFocusClear = false;
    }

    // The focus point is in the depth texture's coordinates, after wings and margin (NativeLeft and NativeTop).
    int topWidth = std::max(frame.TopWidth, 1);
    float focusU = (depthOfField.FocusX + (float)frame.NativeLeft()) / topWidth;
    float focusV = (depthOfField.FocusY + frame.NativeTop()) / frame.TopScreenHeight();
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, frame.DepthTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE0);

    PassTarget& focus = passes.FocusTargets[passes.NextFocus];
    PassTarget& lastFocus = passes.FocusTargets[1 - passes.NextFocus];
    float focusAgeStep = passes.FocusFrameCount % 2 == 0 ? 1.f : 0.f;
    passes.FocusFrameCount++;
    glViewport(0, 0, 1, 1);
    passes.Focus.RenderTo(focus, lastFocus.Texture, 1, 1, frame.TopWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetDepthOfField(depthOfField, focusU, focusV, focusAgeStep, depthProjection); });
    // Nearest, as the focus's bytes can't be mixed either (its target is made linear)
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, focus.Texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE0);

    glViewport(0, 0, chain.InputWidth, chain.InputHeight);
    HazePasses* hazePasses = haze ? WithHaze.Get() : nullptr;
    PassTarget& radiusTarget = passes.Radius.Target;
    auto setUniforms = [&](const Shader& shader)
    {
        shader.SetDepthOfField(depthOfField, focusU, focusV, 0.f, depthProjection);
        if (haze)
            shader.SetBloom(*haze);
    };
    // The blur's passes read the radius no farther than the horizontal one reads the color
    chain.BeginRegion(chain.Regions.Color);
    (hazePasses ? hazePasses->Radius : passes.Radius).RenderTo(radiusTarget, chain.InputTexture, chain.InputWidth, chain.InputHeight, frame.TopWidth,
        chain.InputFrame, isBottomScreenWide, setUniforms);
    // Nearest, as its two bytes can't be mixed
    BindDepthTexture(GL_TEXTURE1, radiusTarget.Texture);
    chain.BeginRegion(chain.Regions.BlurRows);
    passes.Horizontal.RenderTo(horizontalTarget, chain.InputTexture, chain.InputWidth, chain.InputHeight, frame.TopWidth, chain.InputFrame, isBottomScreenWide,
        setUniforms);
    chain.BeginRegion(chain.Regions.Output);
    (hazePasses ? hazePasses->Vertical : passes.Vertical).RenderTo(verticalTarget, horizontalTarget.Texture, chain.InputWidth, chain.InputHeight,
        frame.TopWidth, chain.InputFrame, isBottomScreenWide, setUniforms);
    chain.EndRegion();
    chain.InputTexture = verticalTarget.Texture;
    passes.NextFocus = 1 - passes.NextFocus;
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    return true;
}

}
