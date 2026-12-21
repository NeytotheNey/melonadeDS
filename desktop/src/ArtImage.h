// Decodes downloaded art (stb_image, or for WebP WIC on Windows and libwebp on Linux) and rejects images over the size caps.
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace Frontend
{

constexpr int kMaxArtSide = 4096;
constexpr int64_t kMaxArtPixels = 2048ll * 2048;

enum class ImageCheck
{
    Ok,
    NotAnImage,   // not one stb_image or WIC (Linux: libwebp) can read, or too big
    Unsupported,  // a WebP and this Windows has no WebP decoder: says nothing about the image
};
ImageCheck CheckImage(const uint8_t* data, size_t size);
// Windows can decode WebP (WIC has a decoder for it), Linux always can (libwebp); asked once
bool WebpSupported();

struct ArtPixels
{
    std::vector<uint8_t> Rgba; // Width x Height RGBA rows, top row first
    int Width = 0, Height = 0;
};

// Decodes [file] and shrinks it to fit [maxSide]; [topScreenOnly] crops a stacked title screen to the top half.
bool LoadArt(const std::filesystem::path& file, int maxSide, bool topScreenOnly, ArtPixels& out);

}
