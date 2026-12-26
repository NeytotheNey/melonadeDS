// A DS and a GBA ROM with one name in one folder would share one .sav, so neither may start; the rule of the app's SaveFileClash.kt.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "RomFile.h"

namespace Frontend
{

struct LibraryEntry;

// Whether two ROM file names (UTF-8) get the same .sav name; without case, as the ROMs' folder may be.
bool HasSameSaveName(const std::string& fileName, const std::string& otherFileName);

// What the rule needs of a ROM in the save's folder: its file name (an archive's own), and its system.
struct SaveFileUser
{
    std::string FileName;
    RomSystem System;
};
// The first of [others] of the other system that would use the same .sav as [game], null without one.
const SaveFileUser* FindSaveClash(const SaveFileUser& game, const std::vector<SaveFileUser>& others);

// Why [rom] can't have its .sav beside the other files of its folder, for the player; empty when it can. [isSlotRom]: a GBA ROM whatever its ending, for a DS game's slot.
std::string FindSaveClashBeside(const std::filesystem::path& rom, bool isSlotRom = false);

// Fills SaveClash of the games in [games], but for archives not read yet, by the same rule, whose DS and GBA games may be thousands.
void MarkSaveClashes(std::vector<LibraryEntry>& games);

}
