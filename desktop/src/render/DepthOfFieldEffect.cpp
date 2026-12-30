#include "render/DepthOfFieldEffect.h"

#include <algorithm>
#include <cstdio>

namespace Frontend
{

// the focus pass's two 1 x 1 targets, read and written in turns each frame, then the blur's two directions
struct DepthOfFieldEffect::DepthOfFieldPasses
{
    std::unique_ptr<PrePass> Focus[2];
    std::unique_ptr<PrePass> Horizontal, Vertical;
    // the focus target written next, and the focus passes run, as every other one ages a hold
    int NextFocus = 0;
    unsigned FocusFrameCount = 0;
    // Whether the focus targets restart as no focus: when new, and after frames without depth of field.
    bool NeedsFocusClear = true;
};

DepthOfFieldEffect::DepthOfFieldEffect()
    : DepthOfFieldPassesBuilt([this] { return BuildDepthOfFieldPasses(); })
{
}

DepthOfFieldEffect::~DepthOfFieldEffect() = default;

DepthOfFieldEffect::DepthOfFieldPasses* DepthOfFieldEffect::GetPasses()
{
    return DepthOfFieldPassesBuilt.Get();
}

void DepthOfFieldEffect::MarkFocusStale()
{
    if (DepthOfFieldPassesBuilt.Value())
        DepthOfFieldPassesBuilt.Value()->NeedsFocusClear = true;
}

// Depth-of-field blur through [passes]; only for new frames so a redrawn frame does not age a hold.
bool DepthOfFieldEffect::Render(PassChain& chain, DepthOfFieldPasses& passes, const DepthOfField& scriptDepthOfField, const FrameView& frame,
    bool isBottomScreenWide)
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
    bool isReady = passes.Focus[0]->PrepareTarget(1, 1) && passes.Focus[1]->PrepareTarget(1, 1)
        && horizontalTarget.Prepare(chain.InputWidth, chain.InputHeight) && verticalTarget.Prepare(chain.InputWidth, chain.InputHeight);
    if (!isReady)
        return false;
    if (passes.NeedsFocusClear)
    {
        // No focus (RGB 0) and a hold that's run out (A 1), so the first frame takes whatever is at the point
        passes.Focus[0]->Clear(0.f, 0.f, 0.f, 1.f);
        passes.Focus[1]->Clear(0.f, 0.f, 0.f, 1.f);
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

    PrePass& focus = *passes.Focus[passes.NextFocus];
    PrePass& lastFocus = *passes.Focus[1 - passes.NextFocus];
    float focusAgeStep = passes.FocusFrameCount % 2 == 0 ? 1.f : 0.f;
    passes.FocusFrameCount++;
    glViewport(0, 0, 1, 1);
    focus.Render(lastFocus.Texture(), 1, 1, frame.TopWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetDepthOfField(depthOfField, focusU, focusV, focusAgeStep, depthProjection); });
    // Nearest, as the focus's bytes can't be mixed either (its target is made linear)
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, focus.Texture());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE0);

    glViewport(0, 0, chain.InputWidth, chain.InputHeight);
    chain.BeginRegion(chain.Regions.BlurRows);
    passes.Horizontal->RenderTo(horizontalTarget, chain.InputTexture, chain.InputWidth, chain.InputHeight, frame.TopWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetDepthOfField(depthOfField, focusU, focusV, 0.f, depthProjection); });
    chain.BeginRegion(chain.Regions.Output);
    passes.Vertical->RenderTo(verticalTarget, horizontalTarget.Texture, chain.InputWidth, chain.InputHeight, frame.TopWidth, chain.InputFrame, isBottomScreenWide,
        [&](const Shader& shader) { shader.SetDepthOfField(depthOfField, focusU, focusV, 0.f, depthProjection); });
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

std::unique_ptr<DepthOfFieldEffect::DepthOfFieldPasses> DepthOfFieldEffect::BuildDepthOfFieldPasses()
{
    // a program for each focus target, as a PrePass owns its own
    std::unique_ptr<Shader> focus = CreateShaderProgramOrNull(FindShader("DepthOfFieldFocusShader"));
    std::unique_ptr<Shader> otherFocus = CreateShaderProgramOrNull(FindShader("DepthOfFieldFocusShader"));
    std::unique_ptr<Shader> horizontal = CreateShaderProgramOrNull(FindShader("DepthOfFieldHorizontalPrePassShader"));
    std::unique_ptr<Shader> vertical = CreateShaderProgramOrNull(FindShader("DepthOfFieldVerticalPrePassShader"));
    if (!focus || !otherFocus || !horizontal || !vertical)
    {
        // The frame is drawn sharp rather than not at all (what did build goes with the unique_ptrs)
        fprintf(stderr, "depth of field shaders failed to build, so the blur is left out\n");
        return nullptr;
    }
    auto passes = std::make_unique<DepthOfFieldPasses>();
    passes->Focus[0] = std::make_unique<PrePass>(std::move(focus), 1, false);
    passes->Focus[1] = std::make_unique<PrePass>(std::move(otherFocus), 1, false);
    passes->Horizontal = std::make_unique<PrePass>(std::move(horizontal), 1, false);
    passes->Vertical = std::make_unique<PrePass>(std::move(vertical), 1, false);
    return passes;
}

}
