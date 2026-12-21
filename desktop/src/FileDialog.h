// The file dialog for ROMs, folders and background images: IFileOpenDialog on Windows, the desktop portal on Linux; it is modal and runs on the UI thread
#pragma once

#include <optional>
#include <string>

#include <SDL.h>

namespace Frontend
{

// Returns the picked ROM (UTF-8), or nothing if cancelled; .zip and .7z are unpacked before boot.
std::optional<std::string> OpenRomDialog(SDL_Window* parent, const std::string& startDir);
// a folder the user picked (the BIOS folders), the same way
std::optional<std::string> OpenFolderDialog(SDL_Window* parent, const std::string& startDir);
// a GBA ROM (.gba), for a game's GBA slot
std::optional<std::string> OpenGbaRomDialog(SDL_Window* parent, const std::string& startDir);
// an image or SVG for a layout's background
std::optional<std::string> OpenImageDialog(SDL_Window* parent);

}
