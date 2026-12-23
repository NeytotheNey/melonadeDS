// What a scene dump says OpenGL made of a frame, and how far the Vulkan renderer's parts and images are from it
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "GPU3D_Vulkan_Types.h"
#include "SceneDumpFormat.h"
#include "SceneDumpInput.h"

// One image as numbers: colors and attributes packed R, G, B, A, depth in 24-bit units, stencil values.
using Pixels = std::vector<uint32_t>;

struct ImageDifference
{
    size_t Count = 0;  // pixels that differ at all
    size_t Over = 0;   // and by more than the tolerance
    uint32_t Max = 0;  // the largest difference, of a channel for colors and attributes
    int FirstX = 0, FirstY = 0;
    uint32_t FirstGL = 0, FirstVulkan = 0;
    int Left = 0, Top = 0, Right = 0, Bottom = 0;  // the box around all of them, inclusive
};

// How far two pixels of a SceneDump::ImageKind are apart.
uint32_t PixelDistance(uint32_t kind, uint32_t a, uint32_t b);
// Both images are width * height pixels.
ImageDifference CompareImages(const Pixels& gl, const Pixels& vulkan, int width, int height, uint32_t kind, uint32_t tolerance);

// False when the dump lacks the image.
bool ReadImage(const SceneDump::Reader& dump, uint32_t stage, uint32_t kind, Pixels& pixels);
// GLRenderer::GetLine's 256 x 192 words of the dump's native picture; false when the dump lacks it.
bool ReadCapture(const SceneDump::Reader& dump, Pixels& pixels);
// OpenGL's image, Vulkan's and the difference side by side, a pixel that differs at least half bright.
bool WriteDifferencePng(const std::string& path, const Pixels& gl, const Pixels& vulkan, int width, int height, uint32_t kind);

// OpenGL's scene and draws in the Vulkan renderer's form.
struct GLScene
{
    melonDS::VkScene Scene;
    melonDS::VkDrawList Draws;
    // how many of Draws are done at the end of each SceneDump::Stage
    uint32_t StageDraws[SceneDump::Stage_Count];
};

// Returns what the dump lacks or a pipeline key can't say, empty when all went well.
std::string ReadGLScene(const SceneDump::Reader& dump, const SceneDumpInput& input, GLScene& gl);

// OpenGL gives a line whose vertices are all on one pixel one index, which pairs up with the next line's; the Vulkan renderer leaves it out.
// Takes those out of gl and returns how many there were.
uint32_t DropStrayIndices(GLScene& gl);

struct PartDifference
{
    const char* File;  // the core's, that makes this part
    std::string Text;
};

// Byte for byte, the first difference of each part; empty when all are the same.
std::vector<PartDifference> CompareScenes(const melonDS::VkScene& gl, const melonDS::VkScene& vulkan);
std::vector<PartDifference> CompareDraws(const melonDS::VkDrawList& gl, const melonDS::VkDrawList& vulkan);
