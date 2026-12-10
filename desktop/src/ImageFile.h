// PNG read and write through WIC, for savestate screenshots and Lua images.
#pragma once

#include <filesystem>
#include <vector>

#include "types.h"

namespace Frontend
{

// [rgba] is width x height RGBA rows, top row first
bool WritePng(const std::filesystem::path& path, const std::vector<melonDS::u8>& rgba, int width, int height);
// the size of an image WIC can decode, from its header, without decoding its pixels
bool ReadImageSize(const std::filesystem::path& path, int& width, int& height);
// any image WIC can decode (up to 8192 pixels a side), as unpremultiplied RGBA rows, top row first
bool ReadImage(const std::filesystem::path& path, std::vector<melonDS::u8>& rgba, int& width, int& height);

}
