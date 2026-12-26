// Port of PrePass.kt: one pass of a VideoFilterPipeline into its own target or one of PassChain's shared targets; UI thread, GL current.
#pragma once

#include <memory>

#include "render/Shader.h"

namespace Frontend
{

// What the passes need of the frame: the top half's and the whole frame's rows in DS pixels, and the sun guard band.
struct PassFrame
{
    int TopScreenHeight = 0, FrameHeight = 0;
    MelonDSAndroid::FrameGuard Guard;
};

// a pass's target: an RGBA8 texture and the framebuffer that draws into it, made on the first Prepare
class PassTarget
{
public:
    PassTarget() = default;
    ~PassTarget() { Delete(); }
    PassTarget(const PassTarget&) = delete;
    PassTarget& operator=(const PassTarget&) = delete;

    GLuint Texture = 0;

    // the texture at [width] x [height], made again on a new size; whether its framebuffer can be drawn to
    bool Prepare(int width, int height);
    void Bind() const { glBindFramebuffer(GL_FRAMEBUFFER, Framebuffer); }
    // the target, made with Prepare, filled with one color; glClearBufferfv leaves the renderer's clear color as it was
    void Clear(float red, float green, float blue, float alpha);
    void Delete();

private:
    GLuint Framebuffer = 0;
    int Width = 0, Height = 0;
    bool IsFramebufferComplete = false;
};

// one pass, [Scale] times its input on each axis, into its own target or one the PassChain shares
class PrePass
{
public:
    PrePass(std::unique_ptr<Shader> shader, int scale, bool nativeResolutionOnly)
        : Scale(scale), NativeResolutionOnly(nativeResolutionOnly), Program(std::move(shader)) {}
    PrePass(const PrePass&) = delete;
    PrePass& operator=(const PrePass&) = delete;

    const int Scale;
    const bool NativeResolutionOnly;
    // its own target, which a pass that writes the chain's shared targets never makes
    PassTarget Target;
    GLuint Texture() const { return Target.Texture; }

    // its own target at [width] x [height], made again on a new size; whether its framebuffer can be drawn to
    bool PrepareTarget(int width, int height) { return Target.Prepare(width, height); }

    // the input through this pass's shader into its own target, [setUniforms] setting its own; the caller binds the quad, viewport and blending
    template <typename SetUniforms>
    void Render(GLuint inputTexture, int inputWidth, int inputHeight, int topScreenWidth, const PassFrame& frame, bool isBottomScreenWide,
        SetUniforms&& setUniforms)
    {
        RenderTo(Target, inputTexture, inputWidth, inputHeight, topScreenWidth, frame, isBottomScreenWide, setUniforms);
    }

    // as Render, into [target]
    template <typename SetUniforms>
    void RenderTo(const PassTarget& target, GLuint inputTexture, int inputWidth, int inputHeight, int topScreenWidth, const PassFrame& frame,
        bool isBottomScreenWide, SetUniforms&& setUniforms)
    {
        const Shader& shader = BeginRender(target, inputTexture, inputWidth, inputHeight, topScreenWidth, frame, isBottomScreenWide);
        setUniforms(shader);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    // the target, the shader and the input bound with the uniforms every pass has; the shader for Render's own
    const Shader& BeginRender(const PassTarget& target, GLuint inputTexture, int inputWidth, int inputHeight, int topScreenWidth, const PassFrame& frame,
        bool isBottomScreenWide);

    // its own target filled with one color; call after PrepareTarget
    void Clear(float red, float green, float blue, float alpha) { Target.Clear(red, green, blue, alpha); }

private:
    std::unique_ptr<Shader> Program;
};

}
