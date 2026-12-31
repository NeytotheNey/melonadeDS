#include "Files.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>

#include "miniz.h"

using melonDS::u8;
using melonDS::u32;

std::vector<u8> readFile(const std::string& path, size_t maxSize)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error))
        throw std::runtime_error("there is no file " + path);
    const uintmax_t size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > maxSize)
        throw std::runtime_error(path + " is empty or larger than such a file can be (" + std::to_string(maxSize) + " bytes)");

    std::vector<u8> data(size);
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(data.data()), (std::streamsize) size))
        throw std::runtime_error("cannot read " + path);
    return data;
}

void writeFile(const std::string& path, const void* data, size_t size)
{
    std::ofstream file(path, std::ios::binary);
    file.write(static_cast<const char*>(data), (std::streamsize) size);
    file.close();
    if (!file)
        throw std::runtime_error("cannot write " + path);
}

void writePng(const std::string& path, const std::vector<u32>& pixels, int width, int height)
{
    std::vector<u8> rgb;
    rgb.reserve(pixels.size() * 3);
    for (const u32 pixel : pixels)
        rgb.insert(rgb.end(), { (u8) pixel, (u8) (pixel >> 8), (u8) (pixel >> 16) });

    size_t size = 0;
    const std::unique_ptr<void, decltype(&mz_free)> png(tdefl_write_image_to_png_file_in_memory(rgb.data(), width, height, 3, &size), mz_free);
    if (!png)
        throw std::runtime_error("cannot make the picture " + path);
    writeFile(path, png.get(), size);
}

void checkIsNoInput(const std::string& output, const std::vector<std::string>& inputs)
{
    for (const std::string& input : inputs)
    {
        // An error here is an output that doesn't exist yet
        std::error_code error;
        if (std::filesystem::equivalent(output, input, error) && !error)
            throw std::runtime_error(output + " would write over a file it reads; use another folder or name");
    }
}

std::optional<u32> parseNumber(const std::string& text, u32 max)
{
    const bool isHex = text.starts_with("0x") || text.starts_with("0X");
    const char* end = text.data() + text.size();
    u32 value = 0;
    const auto result = std::from_chars(text.data() + (isHex ? 2 : 0), end, value, isHex ? 16 : 10);
    if (result.ec != std::errc() || result.ptr != end || value > max)
        return std::nullopt;
    return value;
}
