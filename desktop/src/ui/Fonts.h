// The UI's fonts: Jersey 10, JetBrains Mono, Roboto and the icon font from the exe or the data folder, and the system's CJK fonts merged in as fallbacks.
#pragma once

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstddef>
#include <utility>
#include <vector>

#include "imgui.h"

namespace Ui
{

bool LoadResource(int id, std::vector<unsigned char>& out);
// [wholeAdvance]: each letter on a whole pixel, for the mono font
ImFont* AddFont(std::vector<unsigned char>& data, const char* name, bool wholeAdvance = false);
// [data]'s letters for those the font added last lacks, [scale] times its size
void MergeFont(std::vector<unsigned char>& data, const char* name, float scale);
// the system's CJK fonts merged into the font added last, [scale] times its size
#ifdef _WIN32
void AddFallbacks(const std::vector<const wchar_t*>& files, float scale, std::vector<std::pair<HANDLE, const void*>>& mapped);
#else
void AddFallbacks(int weight, const char* label, float scale, std::vector<std::pair<void*, size_t>>& mapped);
#endif

}
