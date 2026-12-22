// Port of PrePass.kt: one pass of a VideoFilterPipeline into a texture of its own; UI thread, GL current.
#pragma once

#include <memory>

#include "render/Shader.h"

namespace Frontend
{

// What the passes need of the frame: the top half's rows and the sun guard band.
struct PassFrame
{
    int TopScreenHeight = 0;
    MelonDSAndroid::FrameGuard Guard;
};

// one pass, [Scale] times its input on each axis, into a texture of its own
class PrePass
{
public:
    PrePass(std::unique_ptr<Shader> shader, int scale, bool nativeResolutionOnly)
        : Scale(scale), NativeResolutionOnly(nativeResolutionOnly), Program(std::move(shader)) {}
    ~PrePass() { DeleteTarget(); }
    PrePass(const PrePass&) = delete;
    PrePass& operator=(const PrePass&) = delete;

    const int Scale;
    const bool NativeResolutionOnly;
    GLuint Texture = 0;

    // the target texture at [width] x [height], made again on a new size; whether its framebuffer can be drawn to
    bool PrepareTarget(int width, int height);

    // the input through this pass's shader into the target, [setUniforms] setting its own; the caller binds the quad, viewport and blending
    template <typename SetUniforms>
    void Render(GLuint inputTexture, int inputWidth, int inputHeight, int topScreenWidth, const PassFrame& frame, bool isBottomScreenWide,
        SetUniforms&& setUniforms)
    {
        const Shader& shader = BeginRender(inputTexture, inputWidth, inputHeight, topScreenWidth, frame, isBottomScreenWide);
        setUniforms(shader);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    // the target, the shader and the input bound with the uniforms every pass has; the shader for Render's own
    const Shader& BeginRender(GLuint inputTexture, int inputWidth, int inputHeight, int topScreenWidth, const PassFrame& frame, bool isBottomScreenWide);

    // the target, made with PrepareTarget, filled with one color; glClearBufferfv leaves the renderer's clear color as it was
    void Clear(float red, float green, float blue, float alpha);

private:
    void DeleteTarget();

    std::unique_ptr<Shader> Program;
    GLuint Framebuffer = 0;
    int Width = 0, Height = 0;
    bool IsFramebufferComplete = false;
};

}
