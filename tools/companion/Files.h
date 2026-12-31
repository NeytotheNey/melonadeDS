#ifndef COMPANION_TOOLS_FILES_H
#define COMPANION_TOOLS_FILES_H

#include <cstddef>
#include <optional>
#include <string>
#include <vector>
#include "types.h"

// All of these throw a std::runtime_error with the file's name in it

/** The whole file, which must have at least one and at most [maxSize] bytes. */
std::vector<melonDS::u8> readFile(const std::string& path, size_t maxSize);
void writeFile(const std::string& path, const void* data, size_t size);
/** [pixels] are 0xAABBGGRR, as mGBA has them. */
void writePng(const std::string& path, const std::vector<melonDS::u32>& pixels, int width, int height);
/** Refuses an [output] that is one of the [inputs]. */
void checkIsNoInput(const std::string& output, const std::vector<std::string>& inputs);

/** The whole of [text] as a number, decimal or from 0x on hexadecimal; null for anything else or one above [max]. */
std::optional<melonDS::u32> parseNumber(const std::string& text, melonDS::u32 max);

#endif //COMPANION_TOOLS_FILES_H
