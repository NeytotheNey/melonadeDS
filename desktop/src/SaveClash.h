// A DS and a GBA ROM with one name in one folder would share one .sav, so neither may start; the rule of the app's SaveFileClash.kt.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "RomFile.h"

namespace Frontend
{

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

// The file beside [rom] that FindSaveClash finds, by name (UTF-8), empty without one; it only reads names, in the folder and in archives of that name.
std::string FindSaveClashBeside(const std::filesystem::path& rom);
// what the player is told about [clash] (FindSaveClashBeside's)
std::string SaveClashText(const std::string& clash);

}
