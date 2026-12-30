#include "render/PassChain.h"

#include <algorithm>
#include <iterator>

namespace Frontend
{

PassChain::~PassChain()
{
    if (QuadVao)
    {
        glDeleteVertexArrays(1, &QuadVao);
        glDeleteBuffers(1, &QuadVbo);
    }
}

bool PassChain::RenderPass(PrePass& pass, int topScreenWidth, bool isBottomScreenWide, const std::optional<TiltShift>& tiltShift, bool isShared,
    const PassRegion* region, const PassRegion* otherRegion)
{
    BeginPasses();
    int outputWidth = InputWidth * pass.Scale;
    int outputHeight = InputHeight * pass.Scale;
    PassTarget& target = isShared ? NextTarget() : pass.Target;
    if (!target.Prepare(outputWidth, outputHeight))
        return false;
    glViewport(0, 0, outputWidth, outputHeight);
    if (region)
        BeginRegion(*region);
    pass.RenderTo(target, InputTexture, InputWidth, InputHeight, topScreenWidth, InputFrame, isBottomScreenWide, [&](const Shader& shader) {
        if (tiltShift)
            shader.SetTiltShift(*tiltShift);
    });
    if (otherRegion)
    {
        BeginRegion(*otherRegion);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    EndRegion();
    InputTexture = target.Texture;
    InputWidth = outputWidth;
    InputHeight = outputHeight;
    return true;
}

void PassChain::BeginRegion(const PassRegion& region)
{
    glEnable(GL_SCISSOR_TEST);
    glScissor(region.Left, region.Top, region.Width(), region.Height());
}

void PassChain::EndRegion()
{
    glDisable(GL_SCISSOR_TEST);
}

PassTarget& PassChain::NextTarget()
{
    // one is always left of the three
    return *std::find_if(std::begin(SharedTargets), std::end(SharedTargets) - 1,
        [this](const PassTarget& t) { return !t.Texture || (t.Texture != InputTexture && t.Texture != BottomTexture); });
}

PassTarget& PassChain::TargetAfter(const PassTarget& target)
{
    return *std::find_if(std::begin(SharedTargets), std::end(SharedTargets) - 1,
        [&](const PassTarget& t) { return &t != &target && (!t.Texture || t.Texture != BottomTexture); });
}

// the GL state the passes change saved and their quad bound, before a frame's first pass
void PassChain::BeginPasses()
{
    if (IsStateSaved)
        return;
    SaveState();
    IsStateSaved = true;
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glActiveTexture(GL_TEXTURE0);
    BindQuad();
}

void PassChain::BindQuad()
{
    if (!QuadVao)
        CreateQuad();
    glBindVertexArray(QuadVao);
    glBindBuffer(GL_ARRAY_BUFFER, QuadVbo);
}

void PassChain::CreateQuad()
{
    // Full-target quad whose UVs map target texel centers onto source texel (quadrant) centers
    const float vertexData[] = {
        // Position  UVs
        -1.f, -1.f,  0.f, 0.f,
        1.f, -1.f,   1.f, 0.f,
        -1.f, 1.f,   0.f, 1.f,
        1.f, 1.f,    1.f, 1.f,
    };
    glGenVertexArrays(1, &QuadVao);
    glGenBuffers(1, &QuadVbo);
    glBindVertexArray(QuadVao);
    glBindBuffer(GL_ARRAY_BUFFER, QuadVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertexData), vertexData, GL_STATIC_DRAW);
}

// Only the state that the renderer doesn't set again before drawing: the target (the window), its viewport, scissor and blending
void PassChain::SaveState()
{
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &SavedDrawFramebuffer);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &SavedReadFramebuffer);
    glGetIntegerv(GL_VIEWPORT, SavedViewport);
    SavedBlendEnabled = glIsEnabled(GL_BLEND);
    glGetIntegerv(GL_SCISSOR_BOX, SavedScissor);
    SavedScissorEnabled = glIsEnabled(GL_SCISSOR_TEST);
}

void PassChain::RestoreState()
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)SavedDrawFramebuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)SavedReadFramebuffer);
    glViewport(SavedViewport[0], SavedViewport[1], SavedViewport[2], SavedViewport[3]);
    if (SavedBlendEnabled)
        glEnable(GL_BLEND);
    glScissor(SavedScissor[0], SavedScissor[1], SavedScissor[2], SavedScissor[3]);
    if (SavedScissorEnabled)
        glEnable(GL_SCISSOR_TEST);
    else
        glDisable(GL_SCISSOR_TEST);
}

const ShaderProgramSource* FindShader(const char* name)
{
    const ShaderLibrary* library = ShaderLibrary::Get();
    return library ? library->Find(name) : nullptr;
}

// the frame's depth texture [texture] on [unit], nearest since its values can't be mixed; leaves unit 0 active
void BindDepthTexture(GLenum unit, GLuint texture)
{
    glActiveTexture(unit);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE0);
}

void UnbindTexture(GLenum unit)
{
    glActiveTexture(unit);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
}

}
