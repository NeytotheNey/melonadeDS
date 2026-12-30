// Ports of Shader.kt and ShaderFactory.kt; UI thread only, GL context current.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "PlatformOGL.h"
#include "renderer/SunGuard.h"
#include "render/ShaderLibrary.h"

namespace Frontend
{

struct TiltShift;
struct Bloom;
struct DepthOfField;
struct Shade;
struct Sun;

class Shader
{
public:
    Shader(GLuint program, GLenum textureFiltering);
    ~Shader();
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;

    // GL_NEAREST or GL_LINEAR, what the shader samples its input with
    const GLenum TextureFilter;
    GLint AttribUv = -1, AttribPos = -1, AttribAlpha = -1;
    GLint UniformTex = -1;

    // the program, with its vertex attribute arrays enabled on the bound vertex array
    void Use() const;
    // each one only where the shader declares the uniform; call after Use()
    void SetTextureSize(int width, int height) const;
    void SetTopScreenWidth(int width) const;
    // the rows in DS pixels of the top screen's half (192 plus the WideMelon camera's margin on both sides) and of the whole frame, as
    // frameLayout's v coordinates and rows
    void SetFrameLayout(int topScreenHeight, int frameHeight) const;
    // The sun guard band in DS pixels (left, right, top, bottom), so native columns and the vignette are placed right.
    void SetTopScreenGuard(const MelonDSAndroid::FrameGuard& guard) const;
    // The columns beside the shown top screen, which can be off center, unlike SetTopScreenGuard's.
    void SetShownGuard(const MelonDSAndroid::FrameGuard& guard) const;
    void SetBottomScreenWide(bool isBottomScreenWide) const;
    void SetTiltShift(const TiltShift& tiltShift) const;
    // Bloom, vignette, haze and lights uniforms; the constructor puts glow on unit 1, depth on unit 1 or 2.
    void SetBloom(const Bloom& bloom) const;
    // Depth of field uniforms: radius, range, falloff, focus point, focus age; depth on unit 1, focus on unit 2.
    void SetDepthOfField(const DepthOfField& depthOfField, float focusU, float focusV, float focusAgeStep, const float* depthProjection) const;
    // Shading uniforms: strength, radius, range, tint; depth on unit 1, blurred depth on unit 2.
    void SetShade(const Shade& shade) const;
    // Sun shadow uniforms and depth camera (column-major matrices, viewport); direction is normalized here.
    void SetSun(const Sun& sun, const float* projection, const float* inverse, const float* viewport) const;
    // GPU::Comp1x: which screens are at 1x, the frame's scale and theirs
    void SetHalvesAt1x(int halvesAt1x, int scale, int halfScale) const;

private:
    void SetSamplerUnit(const char* name, int unit) const;

    GLuint Program;
    GLint UniformTexSize = -1, UniformTopScreenWidth = -1, UniformFrameLayout = -1, UniformBottomScreenWide = -1;
    GLint UniformTopScreenGuard = -1;
    GLint UniformTiltShift = -1, UniformTiltShiftBoost = -1;
    GLint UniformBloom = -1, UniformVignette = -1, UniformShownGuard = -1;
    GLint UniformHaze = -1, UniformHazeColor = -1, UniformBloomLights = -1;
    GLint UniformDepthOfField = -1, UniformDepthFocus = -1, UniformDepthProjection = -1;
    GLint UniformShade = -1, UniformShadeColor = -1;
    GLint UniformSun = -1, UniformSunDirection = -1, UniformSunSoftness = -1, UniformSunColor = -1, UniformSunProjection = -1;
    GLint UniformSunInverse = -1, UniformSunViewport = -1, UniformSunNear = -1;
    GLint UniformHalvesAt1x = -1;
};

// A GL object built on the first Get, whose failure (null) is remembered so it isn't tried again (BuiltOnce in PrePass.kt).
template <typename T>
class BuiltOnce
{
public:
    explicit BuiltOnce(std::function<std::unique_ptr<T>()> build) : Build(std::move(build)) {}

    T* Get()
    {
        if (!IsBuilt)
        {
            IsBuilt = true;
            Built = Build();
        }
        return Built.get();
    }
    // what was built, null before the first Get and after a failure
    T* Value() const { return Built.get(); }
    // whether the build was tried and gave nothing
    bool HasFailed() const { return IsBuilt && !Built; }

private:
    std::function<std::unique_ptr<T>()> Build;
    std::unique_ptr<T> Built;
    bool IsBuilt = false;
};

// ScreenColors.kt: the color profile the screen shader gives the picture
enum class ScreenColors { None, Ds, Gba };

// The fragment shader as compiled: the define of [screenColors] and [extraDefines] after #version.
std::string FragmentShaderSource(const ShaderProgramSource& source, ScreenColors screenColors, const std::vector<std::string>& extraDefines = {});

// ShaderFactory.createShaderProgramOrNull: [source] compiled and linked, null (logged, nothing left behind) if it doesn't build
std::unique_ptr<Shader> CreateShaderProgramOrNull(const ShaderProgramSource* source, ScreenColors screenColors = ScreenColors::None,
    const std::vector<std::string>& extraDefines = {});

// The screen shader, or the no-filter one if it does not build ([fallback] set); null if neither builds.
std::unique_ptr<Shader> CreateScreenShaderProgram(const ShaderProgramSource* source, ScreenColors screenColors, bool& fallback);

}
