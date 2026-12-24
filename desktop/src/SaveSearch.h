// Looks for a game's saves and savestates in every folder they can be in, each folder on its own thread; it changes no file.
#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "SaveBackupNames.h"
#include "SaveDecision.h"
#include "SaveLocations.h"

namespace Frontend
{

class FolderProbe;

// What a search needs, copied on the UI thread, so the search itself can run on any.
struct SaveQuery
{
    std::filesystem::path Rom, ProfileDir;
    SaveSettings Settings;
    std::optional<SaveRecord> Own;
    struct Namesake
    {
        std::string Rom;
        // as the library or its record has them, 0 when unknown
        uint64_t RomSize = 0;
        int64_t RomTime = 0;
        std::optional<SaveRecord> Record;
    };
    // the games with the ROM's save name that the library, the recent games and the records have
    std::vector<Namesake> Namesakes;
};

// how long a folder may take to answer
constexpr std::chrono::milliseconds SAVE_FOLDER_LIMIT(2000);

// a save folder is or was set, or the profile has kept saves; else the save is beside the ROM as it always was
bool HasSaveFolders(const SaveSettings& settings, const std::filesystem::path& profileDir);

// Any thread. With no save folder set it only looks where states of an "Internal" location are; else it waits [limit] at most.
SaveSearch SearchSaves(const SaveQuery& query, FolderProbe& probe, std::chrono::milliseconds limit = SAVE_FOLDER_LIMIT);

// the profile's folder for saves kept when their drive was gone, one folder each
std::filesystem::path KeptSavesFolder(const std::filesystem::path& profileDir);
// where the save [save] is kept now, in a folder no other one has
std::filesystem::path KeptSaveFile(const std::filesystem::path& profileDir, const std::filesystem::path& save, const BackupTime& now);

}
