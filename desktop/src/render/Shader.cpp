#include "render/Shader.h"

#include <array>
#include <cmath>
#include <cstdio>

#include "GLProfile.h"
#include "render/PresentFrame.h"

namespace Frontend
{

namespace
{

// the app's SCREEN_GAP (domain/model/NDS.kt)
constexpr int SCREEN_GAP = 2;

GLuint CompileShader(GLenum type, const std::string& code, const std::string& name)
{
    GLuint shader = glCreateShader(type);
    if (!shader)
        return 0;
    const char* parts[] = {MissingVersionLine(code), code.c_str()};
    glShaderSource(shader, 2, parts, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE)
    {
        char log[2048] = {};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        fprintf(stderr, "shader %s (%s) didn't compile: %s\n", name.c_str(), type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint LinkProgram(GLuint vertex, GLuint fragment, const std::string& name)
{
    GLuint program = glCreateProgram();
    if (!program)
        return 0;
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE)
    {
        char log[2048] = {};
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        fprintf(stderr, "shader %s didn't link: %s\n", name.c_str(), log);
        glDeleteProgram(program);
        return 0;
    }
    // the program keeps them; they go with it
    glDetachShader(program, vertex);
    glDetachShader(program, fragment);
    return program;
}

std::string AddDefines(const std::string& code, const std::vector<std::string>& names)
{
    if (names.empty())
        return code;
    std::string defines;
    for (const std::string& name : names)
        defines += "#define " + name + "\n";
    // Nothing but comments and whitespace can come before #version, so the defines go on the line after it
    if (code.rfind("#version", 0) == 0)
    {
        size_t versionLineEnd = code.find('\n');
        if (versionLineEnd != std::string::npos)
            return code.substr(0, versionLineEnd + 1) + defines + code.substr(versionLineEnd + 1);
    }
    return defines + code;
}

// Replaces the app's GL_FRAGMENT_PRECISION_HIGH ifdef with highp, since PC ES drivers ran mediump as 16-bit.
std::string ForDesktop(std::string code, const std::string& name)
{
    static const std::string PRECISION_HEADER = "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
                                                "precision highp float;\n"
                                                "#else\n"
                                                "precision mediump float;\n"
                                                "#endif\n";
    size_t at = code.find(PRECISION_HEADER);
    if (at != std::string::npos)
        code.replace(at, PRECISION_HEADER.size(), "precision highp float;\n");
    else if (code.find("GL_FRAGMENT_PRECISION_HIGH") != std::string::npos)
        fprintf(stderr, "shader %s: its precision header isn't the one the desktop turns into highp (render/Shader.cpp)\n", name.c_str());
    return code;
}

}

Shader::Shader(GLuint program, GLenum textureFiltering)
    : TextureFilter(textureFiltering), Program(program)
{
    glUseProgram(Program);
    AttribUv = glGetAttribLocation(Program, "vUV");
    AttribPos = glGetAttribLocation(Program, "vPos");
    AttribAlpha = glGetAttribLocation(Program, "vAlpha");
    UniformTex = glGetUniformLocation(Program, "tex");
    UniformTexSize = glGetUniformLocation(Program, "texSize");
    UniformTopScreenWidth = glGetUniformLocation(Program, "topScreenWidth");
    UniformTopScreenGuard = glGetUniformLocation(Program, "topScreenGuard");
    UniformFrameLayout = glGetUniformLocation(Program, "frameLayout");
    UniformBottomScreenWide = glGetUniformLocation(Program, "bottomScreenWide");
    UniformTiltShift = glGetUniformLocation(Program, "tiltShift");
    UniformTiltShiftBoost = glGetUniformLocation(Program, "tiltShiftBoost");
    UniformBloom = glGetUniformLocation(Program, "bloom");
    UniformVignette = glGetUniformLocation(Program, "vignette");
    UniformShownScreen = glGetUniformLocation(Program, "shownScreen");
    UniformHaze = glGetUniformLocation(Program, "haze");
    UniformHazeColor = glGetUniformLocation(Program, "hazeColor");
    UniformBloomLights = glGetUniformLocation(Program, "bloomLights");
    UniformDepthOfField = glGetUniformLocation(Program, "depthOfField");
    UniformDepthFocus = glGetUniformLocation(Program, "depthFocus");
    UniformDepthProjection = glGetUniformLocation(Program, "depthProjection");
    UniformShade = glGetUniformLocation(Program, "shade");
    UniformShadeColor = glGetUniformLocation(Program, "shadeColor");
    UniformSun = glGetUniformLocation(Program, "sun");
    UniformSunDirection = glGetUniformLocation(Program, "sunDirection");
    UniformSunSoftness = glGetUniformLocation(Program, "sunSoftness");
    UniformSunColor = glGetUniformLocation(Program, "sunColor");
    UniformSunProjection = glGetUniformLocation(Program, "sunProjection");
    UniformSunNear = glGetUniformLocation(Program, "sunNear");
    UniformSunInverse = glGetUniformLocation(Program, "sunInverse");
    UniformSunViewport = glGetUniformLocation(Program, "sunViewport");
    UniformHalvesAt1x = glGetUniformLocation(Program, "halvesAt1x");
    // Each sampler always reads the same texture unit, so the units are set once here rather than on each draw
    SetSamplerUnit("tex", 0);
    SetSamplerUnit("glowTex", 1);
    SetSamplerUnit("depthTex", 1);
    SetSamplerUnit("radiusTex", 1);
    SetSamplerUnit("hazeDepthTex", 2);
    SetSamplerUnit("focusTex", 2);
    SetSamplerUnit("shadeDepthTex", 1);
    SetSamplerUnit("shadeBlurTex", 2);
    SetSamplerUnit("sunDepthTex", 1);
    SetSamplerUnit("sunMaskTex", 2);
    SetSamplerUnit("coordXTex", 1);
    SetSamplerUnit("coordYTex", 2);
    glUseProgram(0);
}

void Shader::SetSamplerUnit(const char* name, int unit) const
{
    GLint location = glGetUniformLocation(Program, name);
    if (location >= 0)
        glUniform1i(location, unit);
}

Shader::~Shader()
{
    glDeleteProgram(Program);
}

void Shader::Use() const
{
    glUseProgram(Program);
    // only the attributes the program has: -1 is GL_INVALID_VALUE here, where the app enables it anyway
    if (AttribUv >= 0)
        glEnableVertexAttribArray(AttribUv);
    if (AttribPos >= 0)
        glEnableVertexAttribArray(AttribPos);
    if (AttribAlpha >= 0)
        glEnableVertexAttribArray(AttribAlpha);
}

void Shader::SetTextureSize(int width, int height) const
{
    if (UniformTexSize >= 0)
        glUniform2f(UniformTexSize, (float)width, (float)height);
}

void Shader::SetTopScreenWidth(int width) const
{
    if (UniformTopScreenWidth >= 0)
        glUniform1f(UniformTopScreenWidth, (float)width);
}

void Shader::SetFrameLayout(int topScreenHeight, int frameHeight) const
{
    if (UniformFrameLayout >= 0)
    {
        // Screen band v coordinates, worked out in float like the constants they replace; past 1 in a one-screen frame, whose rows are all the top's.
        float frameRows = (float)frameHeight;
        glUniform4f(UniformFrameLayout, topScreenHeight / frameRows, (topScreenHeight + SCREEN_GAP) / frameRows,
            (topScreenHeight + SCREEN_GAP / 2) / frameRows, frameRows);
    }
}

void Shader::SetTopScreenGuard(const MelonDSAndroid::FrameGuard& guard) const
{
    if (UniformTopScreenGuard >= 0)
        glUniform4f(UniformTopScreenGuard, (float)guard.left, (float)guard.right, (float)guard.top, (float)guard.bottom);
}

void Shader::SetShownScreen(const FrameView& frame) const
{
    if (UniformShownScreen >= 0)
        glUniform4f(UniformShownScreen, frame.ShownLeft(), frame.ShownRight(), frame.ShownTop(), frame.ShownBottom());
}

void Shader::SetBottomScreenWide(bool isBottomScreenWide) const
{
    if (UniformBottomScreenWide >= 0)
        glUniform1f(UniformBottomScreenWide, isBottomScreenWide ? 1.f : 0.f);
}

void Shader::SetTiltShift(const TiltShift& tiltShift) const
{
    if (UniformTiltShift >= 0)
        glUniform4f(UniformTiltShift, tiltShift.BandTop(), tiltShift.BandBottom(), tiltShift.TopRadius(), tiltShift.BottomRadius());
    if (UniformTiltShiftBoost >= 0)
        glUniform2f(UniformTiltShiftBoost, tiltShift.AppliedSaturation(), tiltShift.AppliedContrast());
}

void Shader::SetBloom(const Bloom& bloom) const
{
    if (UniformBloom >= 0)
        glUniform3f(UniformBloom, bloom.Strength, bloom.Threshold, bloom.Radius);
    if (UniformVignette >= 0)
        glUniform2f(UniformVignette, bloom.Vignette, bloom.VignetteSize);
    if (UniformHaze >= 0)
        glUniform3f(UniformHaze, bloom.Haze, bloom.HazeStart, bloom.HazeFalloff);
    if (UniformHazeColor >= 0)
    {
        melonDS::u32 color = bloom.HazeColor;
        glUniform3f(UniformHazeColor, ((color >> 16) & 0xFF) / 255.f, ((color >> 8) & 0xFF) / 255.f, (color & 0xFF) / 255.f);
    }
    if (UniformBloomLights >= 0)
        glUniform2f(UniformBloomLights, bloom.LightThreshold, bloom.LightStrength);
}

void Shader::SetDepthOfField(const DepthOfField& depthOfField, float focusU, float focusV, float focusAgeStep, const float* depthProjection) const
{
    if (UniformDepthOfField >= 0)
        glUniform3f(UniformDepthOfField, depthOfField.AppliedRadius(), depthOfField.Range, depthOfField.Falloff);
    if (UniformDepthFocus >= 0)
        glUniform4f(UniformDepthFocus, depthOfField.FocusDepth, focusU, focusV, focusAgeStep);
    if (UniformDepthProjection >= 0)
        glUniform4f(UniformDepthProjection, depthProjection[0], depthProjection[1], depthProjection[2], depthProjection[3]);
}

void Shader::SetShade(const Shade& shade) const
{
    if (UniformShade >= 0)
        glUniform3f(UniformShade, shade.Strength, shade.Radius, shade.Range);
    if (UniformShadeColor >= 0)
    {
        melonDS::u32 color = shade.Color;
        glUniform3f(UniformShadeColor, ((color >> 16) & 0xFF) / 255.f, ((color >> 8) & 0xFF) / 255.f, (color & 0xFF) / 255.f);
    }
}

void Shader::SetSun(const Sun& sun, const float* projection, const float* inverse, const float* viewport) const
{
    if (UniformSun >= 0)
        glUniform4f(UniformSun, sun.Strength, sun.Length, (float)sun.Steps, sun.Bias);
    if (UniformSunDirection >= 0)
    {
        const std::array<float, 3>& d = sun.Direction;
        float length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        float scale = length > 0.f ? 1.f / length : 0.f;
        glUniform3f(UniformSunDirection, d[0] * scale, d[1] * scale, d[2] * scale);
    }
    if (UniformSunSoftness >= 0)
        glUniform1f(UniformSunSoftness, sun.Softness);
    if (UniformSunColor >= 0)
    {
        melonDS::u32 color = sun.Color;
        glUniform3f(UniformSunColor, ((color >> 16) & 0xFF) / 255.f, ((color >> 8) & 0xFF) / 255.f, (color & 0xFF) / 255.f);
    }
    if (UniformSunProjection >= 0)
        glUniformMatrix4fv(UniformSunProjection, 1, GL_FALSE, projection);
    if (UniformSunNear >= 0)
        glUniform1f(UniformSunNear, sun.Near);
    if (UniformSunInverse >= 0)
        glUniformMatrix4fv(UniformSunInverse, 1, GL_FALSE, inverse);
    if (UniformSunViewport >= 0)
        glUniform4f(UniformSunViewport, viewport[0], viewport[1], viewport[2], viewport[3]);
}

void Shader::SetHalvesAt1x(int halvesAt1x, int scale, int halfScale) const
{
    if (UniformHalvesAt1x >= 0)
        glUniform3i(UniformHalvesAt1x, halvesAt1x, scale, halfScale);
}

std::string FragmentShaderSource(const ShaderProgramSource& source, ScreenColors screenColors, const std::vector<std::string>& extraDefines)
{
    std::vector<std::string> names;
    if (screenColors != ScreenColors::None)
        names.push_back(screenColors == ScreenColors::Ds ? "COLOR_CORRECTION" : "GBA_COLOR_CORRECTION");
    names.insert(names.end(), extraDefines.begin(), extraDefines.end());
    return AddDefines(source.FragmentShaderSource, names);
}

std::unique_ptr<Shader> CreateShaderProgramOrNull(const ShaderProgramSource* source, ScreenColors screenColors, const std::vector<std::string>& extraDefines)
{
    if (!source)
        return nullptr;
    GLuint vertex = CompileShader(GL_VERTEX_SHADER, source->VertexShaderSource, source->Name);
    GLuint fragment = vertex ? CompileShader(GL_FRAGMENT_SHADER, ForDesktop(FragmentShaderSource(*source, screenColors, extraDefines), source->Name),
        source->Name) : 0;
    GLuint program = vertex && fragment ? LinkProgram(vertex, fragment, source->Name) : 0;
    // deleting 0 does nothing; a linked program keeps its own
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    if (!program)
        return nullptr;
    return std::make_unique<Shader>(program, source->Filtering == TextureFiltering::Linear ? GL_LINEAR : GL_NEAREST);
}

std::unique_ptr<Shader> CreateScreenShaderProgram(const ShaderProgramSource* source, ScreenColors screenColors, bool& fallback)
{
    fallback = false;
    const ShaderLibrary* library = ShaderLibrary::Get();
    const ShaderProgramSource* noFilter = library ? library->Find("NoFilterShader") : nullptr;
    if (source == noFilter)
        return CreateShaderProgramOrNull(source, screenColors);

    if (std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(source, screenColors))
        return shader;
    fprintf(stderr, "screen shader %s failed to build, falling back to no filter\n", source ? source->Name.c_str() : "(none)");
    fallback = true;
    return CreateShaderProgramOrNull(noFilter, screenColors);
}

}
