// Where a game's save and savestates are, by the app's use_rom_dir, sram_dir and save_state_location; no UI, and it never changes a file but in MakeNewSave.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Frontend
{

class Settings;

struct SaveSettings
{
    enum class StateLocation { SaveFolder, RomFolder, Internal };

    bool IsBesideRom = true;
    // the save folder, also while it's switched off; empty without one
    std::filesystem::path Folder;
    // PlaceInFileSystem of the folder when it was picked, empty when that isn't known
    std::string FolderPlace;
    StateLocation States = StateLocation::SaveFolder;

    static SaveSettings Read(const Settings& settings);
};

// the settings key of the picked folder and its place in its file system, a list of the two
constexpr const char* SAVE_FOLDER_PLACE_KEY = "desktop_sram_dir_place";

// Linux: the folder's path from its drive's root, which changes when the drive goes and leaves its mount point behind; empty when unknown
std::string PlaceInFileSystem(const std::filesystem::path& folder);

// What a search needs, copied on the UI thread, so the search itself can run on any.
struct SaveQuery
{
    std::filesystem::path Rom;
    SaveSettings Settings;
    // the other games that share the ROM's save name (SharesSaveName)
    std::vector<std::filesystem::path> LibraryGames, RecentGames;
};

// two ROMs' paths (UTF-8) whose saves would be one file in a shared folder; case doesn't count, as some drives ignore it
bool SharesSaveName(std::string_view romA, std::string_view romB);

struct SaveLocation
{
    std::filesystem::path File;
    // where a save was looked for, the settings' place first
    std::vector<std::filesystem::path> Places;
    // no place has a save, so an empty one starts in File
    bool IsNew = false;
    // for the player: what to know about the save picked, or why there's none to use; Log has the paths
    std::string Notice, Error, Log;
};

// the places FindSave looks in, without file work
std::vector<std::filesystem::path> SavePlaces(const SaveQuery& query);
// The settings' place if it has a save, else the other place's, used where it is, else a new one; with only one place, that one unseen.
SaveLocation FindSave(const SaveQuery& query);
// an empty save; false when it can't be made or something has that name by now
bool MakeNewSave(const std::filesystem::path& file);

struct StateFolders
{
    // new states go to the first; the others have states of this game
    std::vector<std::filesystem::path> Folders;
    // the first is the player's save folder, which must never be made anew
    bool IsSaveFolder = false;
    std::string Error, Log;
};

StateFolders FindStates(const SaveQuery& query, const std::filesystem::path& profileDir);

}
