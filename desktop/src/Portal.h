// Linux only: the XDG desktop portal (org.freedesktop.portal.Desktop on the session bus) through sd-bus, for the file dialog, the dark mode and the trash
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Frontend::Portal
{

struct FileFilter
{
    std::string Name;
    std::vector<std::string> Globs;
};

struct OpenFileOptions
{
    std::string ParentWindow; // "x11:<hex id>", or empty
    std::string Title;
    bool Directory = false;
    std::vector<FileFilter> Filters; // the first one is picked at the start
    std::string CurrentFolder;
};

// FileChooser.OpenFile: the picked path, or nothing when cancelled or without a portal; [whileWaiting] runs about every 16 ms until the dialog closes
std::optional<std::string> OpenFile(const OpenFileOptions& options, const std::function<void()>& whileWaiting);
// org.freedesktop.appearance color-scheme: 0 no preference, 1 dark, 2 light; nothing without a portal
std::optional<uint32_t> ColorScheme();
// Trash.TrashFile: true when the portal put the file in the trash
bool TrashFile(const std::string& path);

// a file:// URI's path, percent-decoded; empty when it isn't a local file URI
std::string PathFromFileUri(const std::string& uri);

}
