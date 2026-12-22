// Port of PassChain.kt: the running input of a VideoFilterPipeline's passes, their quad and the GL state saved around them; UI thread, GL current.
#pragma once

#include <optional>

#include "render/PrePass.h"
#include "render/PresentFrame.h"

namespace Frontend
{

// Bloom bright passes for light textures, and the shade and sun apply passes that leave the lights that are on lit.
inline constexpr const char* LIGHTS_DEFINE = "LIGHTS";

// the app's shader [name] from the embedded library; null if it isn't there
const ShaderProgramSource* FindShader(const char* name);

class PassChain
{
public:
    PassChain() = default;
    ~PassChain();
    PassChain(const PassChain&) = delete;
    PassChain& operator=(const PassChain&) = delete;

    // the current input through [pass], into a shared target if [isShared] (scale 1 only); false if it can't be drawn to
    bool RenderPass(PrePass& pass, int topScreenWidth, bool isBottomScreenWide, const std::optional<TiltShift>& tiltShift, bool isShared);
    // the shared target that isn't the current input, for a pass that keeps the input's size; prepare it at that size
    PassTarget& NextTarget() { return OtherTarget(InputTexture); }
    // the shared target that doesn't hold [texture]
    PassTarget& OtherTarget(GLuint texture);
    void BeginPasses();
    // the passes' quad, made on first use
    void BindQuad();
    void SaveState();
    void RestoreState();

    // the next pass's input while RenderPrePasses runs, and whether the state below is saved yet
    GLuint InputTexture = 0;
    int InputWidth = 0, InputHeight = 0;
    PassFrame InputFrame;
    bool IsStateSaved = false;

private:
    void CreateQuad();

    // the two full-size targets that the passes which keep the input's size write in turn
    PassTarget SharedTargets[2];

    GLuint QuadVao = 0, QuadVbo = 0;

    GLint SavedViewport[4] {};
    GLint SavedDrawFramebuffer = 0, SavedReadFramebuffer = 0;
    bool SavedBlendEnabled = false;
};

// the frame's depth texture [texture] on [unit], nearest since its values can't be mixed; leaves unit 0 active
void BindDepthTexture(GLenum unit, GLuint texture);
void UnbindTexture(GLenum unit);

}
