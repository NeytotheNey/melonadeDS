// The file dialog for ROMs, folders and background images: IFileOpenDialog on Windows, the desktop portal on Linux; it is modal and runs on the UI thread
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <SDL.h>

namespace Frontend
{

// a ROM (.zip and .7z are unpacked before boot), a folder, a GBA ROM for a game's GBA slot, an image or SVG for a layout's background, a cheat database, a GBA game's cheat file
enum class PickKind { Rom, Folder, GbaRom, Image, Cheats, GbaCheats };

struct PickText
{
    const char* Title;
    const char* Filter;
    std::vector<std::string> Extensions; // lower case, no dot; none for a folder
};
const PickText& PickTextFor(PickKind kind);

// [path] gets the pick (UTF-8), or stays empty when it's cancelled; false when no dialog could open (Linux without a portal).
bool ShowPickDialog(SDL_Window* parent, const std::string& startDir, PickKind kind, std::optional<std::string>& path);

}
