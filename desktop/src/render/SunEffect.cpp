#include "render/SunEffect.h"

#include <array>
#include <cmath>
#include <cstdio>

namespace Frontend
{

namespace
{

// Inverts the column-major 4x4 [m] in double by cofactors; false and unchanged if singular.
bool InvertMatrix(const std::array<float, 16>& m, std::array<float, 16>& inverse)
{
    double a[16], c[16];
    for (int i = 0; i < 16; i++)
        a[i] = m[i];
    c[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] + a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
    c[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] - a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
    c[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
    c[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] - a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
    c[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] - a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
    c[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] + a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
    c[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
    c[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
    c[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
    c[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
    c[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
    c[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
    c[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
    c[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
    c[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
    c[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
    double det = a[0] * c[0] + a[1] * c[4] + a[2] * c[8] + a[3] * c[12];
    if (det == 0.0 || !std::isfinite(det))
        return false;
    for (int i = 0; i < 16; i++)
        inverse[i] = (float)(c[i] / det);
    return true;
}

}

bool SunEffect::SunCamera::Set(const FrameView& frame)
{
    Projection = frame.DepthProjection;
    Viewport = frame.DepthViewport;
    Viewport[0] += (float)frame.NativeLeft();
    Viewport[1] += (float)frame.NativeTop();
    return Viewport[2] > 0.f && Viewport[3] > 0.f && InvertMatrix(Projection, Inverse);
}

// Sun shadows through [passes]: march at DS resolution, soften, apply by depth; failures skip it, logged once.
void SunEffect::Render(PassChain& chain, SunPasses& passes, const Sun& sun, const FrameView& frame, bool isBottomScreenWide, const std::optional<Bloom>& bloom)
{
    chain.BeginPasses();
    // Without its own apply pass, the lights are shadowed like the rest
    PrePass* lightsApply = Choice.LeavesLights() ? LightsApplyPass.Get() : nullptr;
    PrePass& apply = lightsApply ? *lightsApply : passes.Apply;
    PassTarget& target = chain.NextTarget();
    // The depth texture's size at the internal scale, as for the shading
    int scale = frame.FrameHeight() > 0 ? frame.Height / frame.FrameHeight() : 0;
    int dsWidth = frame.TopWidth;
    int dsHeight = frame.TopScreenHeight();
    int depthWidth = frame.Width;
    int depthHeight = dsHeight * scale;
    // The blur's taps go out to the softness in whole DS pixels, so under 1 it has none
    bool hasSoftness = sun.Softness >= 1.f;
    SunCamera& camera = CameraOfFrame;
    bool isReady = scale > 0 && dsWidth > 0 && camera.Set(frame) && passes.March.PrepareTarget(dsWidth, dsHeight)
        && (!hasSoftness || (passes.Horizontal.PrepareTarget(dsWidth, dsHeight) && passes.Vertical.PrepareTarget(dsWidth, dsHeight)))
        && target.Prepare(chain.InputWidth, chain.InputHeight);
    if (!isReady)
    {
        if (!HasLoggedSunTarget)
        {
            HasLoggedSunTarget = true;
            fprintf(stderr, "a sun shadow target can't be made or the camera can't be inverted, so the shadows are left out\n");
        }
        return;
    }

    PassRegions& regions = chain.Regions;
    regions.UpdateSun(frame, chain.InputWidth, chain.InputHeight, hasSoftness ? sun.Softness : 0.f);
    glViewport(0, 0, dsWidth, dsHeight);
    chain.BeginRegion(regions.SunMarch);
    passes.March.Render(frame.DepthTexture, depthWidth, depthHeight, dsWidth, chain.InputFrame, isBottomScreenWide, [&](const Shader& shader) {
        shader.SetSun(sun, camera.Projection.data(), camera.Inverse.data(), camera.Viewport.data());
    });
    GLuint shadowTexture = passes.March.Texture();
    if (hasSoftness)
    {
        chain.BeginRegion(regions.SunBlurRows);
        passes.Horizontal.Render(shadowTexture, dsWidth, dsHeight, dsWidth, chain.InputFrame, isBottomScreenWide, [&](const Shader& shader) {
            shader.SetSun(sun, camera.Projection.data(), camera.Inverse.data(), camera.Viewport.data());
        });
        chain.BeginRegion(regions.SunMask);
        passes.Vertical.Render(passes.Horizontal.Texture(), dsWidth, dsHeight, dsWidth, chain.InputFrame, isBottomScreenWide, [&](const Shader& shader) {
            shader.SetSun(sun, camera.Projection.data(), camera.Inverse.data(), camera.Viewport.data());
        });
        shadowTexture = passes.Vertical.Texture();
    }

    BindDepthTexture(GL_TEXTURE1, frame.DepthTexture);
    // Nearest too, as its RGB is a depth that can't be mixed
    BindDepthTexture(GL_TEXTURE2, shadowTexture);
    glViewport(0, 0, chain.InputWidth, chain.InputHeight);
    chain.BeginRegion(regions.Color);
    apply.RenderTo(target, chain.InputTexture, chain.InputWidth, chain.InputHeight, frame.TopWidth, chain.InputFrame, isBottomScreenWide, [&](const Shader& shader) {
        if (lightsApply && bloom)
            shader.SetBloom(*bloom);
        shader.SetSun(sun, camera.Projection.data(), camera.Inverse.data(), camera.Viewport.data());
    });
    chain.EndRegion();
    UnbindTexture(GL_TEXTURE1);
    UnbindTexture(GL_TEXTURE2);
    chain.InputTexture = target.Texture;
}

}
