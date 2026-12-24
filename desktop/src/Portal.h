// Linux only: the XDG desktop portal (org.freedesktop.portal.Desktop on the session bus) through sd-bus, for the file dialog, the dark mode and the trash
#pragma once

#include <chrono>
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

// FileChooser.OpenFile: [path] stays empty when cancelled; [keepWaiting] runs about every 16 ms, false gives up. False when there's no portal or it failed.
bool OpenFile(const OpenFileOptions& options, const std::function<bool()>& keepWaiting, std::optional<std::string>& path);
// Whether a Response's [code], [sinceCall] after the call, says that no dialog opened: 2 is a backend's failure, but also some dialogs' window close.
bool IsFailedResponse(uint32_t code, std::chrono::steady_clock::duration sinceCall);
// org.freedesktop.appearance color-scheme: 0 no preference, 1 dark, 2 light; nothing without a portal
std::optional<uint32_t> ColorScheme();
// Trash.TrashFile: true when the portal put the file in the trash
bool TrashFile(const std::string& path);

// a file:// URI's path, percent-decoded; empty when it isn't a local file URI
std::string PathFromFileUri(const std::string& uri);

}
