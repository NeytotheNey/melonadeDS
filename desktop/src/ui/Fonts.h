// The UI's fonts: Roboto and the icon font from the exe or the data folder, and the system's CJK fonts merged in as fallbacks.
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
ImFont* AddFont(std::vector<unsigned char>& data, const char* name);
#ifdef _WIN32
void AddFallbacks(const std::vector<const wchar_t*>& files, std::vector<std::pair<HANDLE, const void*>>& mapped);
#else
void AddFallbacks(int weight, const char* label, std::vector<std::pair<void*, size_t>>& mapped);
#endif

}
