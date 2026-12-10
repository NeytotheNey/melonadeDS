// The app's shaders and filter table from desktop/shaders, embedded in the exe; a test fails on drift.
#pragma once

#include <string>
#include <vector>

namespace Frontend
{

// ShaderProgramSource.TextureFiltering
enum class TextureFiltering { Nearest, Linear };

// ShaderProgramSource: one of the app's shaders, named as the Kotlin property is
struct ShaderProgramSource
{
    std::string Name;
    TextureFiltering Filtering = TextureFiltering::Nearest;
    std::string VertexShaderSource, FragmentShaderSource;
};

// VideoFiltering.kt, in its order
enum class VideoFiltering { None, Linear, Xbr2, Hq2x, Hq4x, Quilez, Lcd, Scanlines, Scale2x, Fxaa, Sharp, Mmpx, Count };

// the enum's name ("NONE", "XBR2"), as the filter table has it; the stored setting is it in lower case (video_filtering)
const char* VideoFilteringName(VideoFiltering filtering);
// [name] as an enum value, any case ("mmpx", "MMPX"); false for none
bool ParseVideoFiltering(const std::string& name, VideoFiltering& filtering);

// VideoFilter.kt's FilterPrePass: [Scale] times its input on each axis, skipped when the 3D is upscaled if [NativeResolutionOnly]
struct FilterPrePass
{
    const ShaderProgramSource* Source = nullptr;
    int Scale = 1;
    bool NativeResolutionOnly = false;
};

// Pre-passes run in order, then the screen shader; [Deband] runs first or folds into the screen shader.
struct VideoFilter
{
    const ShaderProgramSource* ScreenShader = nullptr;
    std::vector<FilterPrePass> PrePasses;
    bool CanFoldDeband = false;
    bool Deband = false;
};

class ShaderLibrary
{
public:
    // the embedded files, read the first time; null (logged) if they're broken, which only a bad export can do
    static const ShaderLibrary* Get();

    // the shader named as the Kotlin property is (NoFilterShader, DebandPrePassShader, ...), null if there's none
    const ShaderProgramSource* Find(const std::string& name) const;
    // The filter for [filtering] with Deband set; the no-filter one if the table lacks it.
    VideoFilter GetFilter(VideoFiltering filtering, bool deband) const;

private:
    bool Load(std::string& error);

    std::vector<ShaderProgramSource> Shaders;
    VideoFilter Filters[(int)VideoFiltering::Count];
    VideoFilter NoFilter;
};

}
