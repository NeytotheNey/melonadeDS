// What the in-app file browser (ui/FileBrowserScreen.cpp) lists: a folder's contents and the places to start from.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Frontend
{

struct BrowserEntry
{
    std::filesystem::path Path;
    std::string Name; // UTF-8
    bool IsFolder = false;
};

// The folders and the files with one of [extensions] (lower case, no dot) in [folder], folders first, by name; false when it can't be read.
bool ListBrowserFolder(const std::filesystem::path& folder, const std::vector<std::string>& extensions, std::vector<BrowserEntry>& entries);
// the folder a browser opens in: [start], or [home] when that isn't a folder (any more)
std::filesystem::path BrowserStart(const std::string& start, const std::filesystem::path& home);
bool IsInFolder(const std::filesystem::path& path, const std::filesystem::path& folder);
std::filesystem::path HomeFolder();
// Linux: the drives mounted under /run/media, as [mountsFile] lists them
std::vector<std::filesystem::path> RemovableDrives(const char* mountsFile = "/proc/self/mounts");

}
