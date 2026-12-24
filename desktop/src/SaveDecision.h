// Which save a game starts with, and where its savestates go: the rules, on what SaveSearch found; no files and no UI.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Frontend
{

// a save by its path (UTF-8) and its folder's place on its drive (PlaceInFileSystem), empty when that isn't known
struct SaveId
{
    std::string File, Place;
    // the same path on another drive is another save
    bool Is(const SaveId& other) const { return File == other.File && (Place == other.Place || Place.empty() || other.Place.empty()); }
};

// What the app remembers per game, in library.db: the save it used last and the saves there were at that time.
struct SaveRecord
{
    SaveId Used;
    // the save had something in it; a game's first one is empty until the game saves
    bool HadData = false;
    std::vector<SaveId> Known;
    // the ROM's file, to know it again when it's moved
    uint64_t RomSize = 0;
    int64_t RomTime = 0;
};

enum class SavePlace { Beside, SaveFolder, Earlier, Kept };
enum class SaveState { Unreachable, Nothing, Empty, Data };

struct FoundSave
{
    SaveId Id;
    SavePlace Where = SavePlace::Beside;
    SaveState State = SaveState::Nothing;
    // why it's Unreachable, after "The save folder ..." or, for a file, "The save ..."
    std::string Problem;
    // its name has other capitals than the ROM's
    bool IsOtherSpelling = false;
    uint64_t Size = 0, Hash = 0;
    int64_t Time = 0; // seconds since 1970
    bool HasBackups = false;
};

// another game with this save name
struct OtherGame
{
    // Moved: the file is gone from there and is the ROM that starts now
    enum class Status { There, Gone, Moved };
    std::string Rom;
    Status State = Status::There;
    std::optional<SaveRecord> Record;
};

struct FoundStates
{
    std::filesystem::path Folder;
    std::string Place;
    // the ROM's own folder, where no other game's states of this name are
    bool IsBeside = false;
    // the player's save folder, which must never be made anew
    bool IsSaveFolder = false;
    bool IsReachable = true, HasStates = false;
};

struct SaveSearch
{
    std::string Rom;
    // a save folder is or was set; else the save is beside the ROM unseen, and nothing is asked or remembered
    bool IsTouched = false;
    // the place the settings name first, then the search's order; never empty
    std::vector<FoundSave> Saves;
    std::vector<OtherGame> Others;
    // where new states go first
    std::vector<FoundStates> States;
    uint64_t RomSize = 0;
    int64_t RomTime = 0;
};

enum class AskReason { None, Several, LastAway, LastGone, LastEmpty, HasBackups, FolderAway, MaybeAnothers };

// the player's pick, for the search it was asked about
struct SaveAnswer
{
    // empty: a new save
    SaveId Picked;
    std::string Seen;
};

struct SaveDecision
{
    enum class Kind { Use, Ask, Refuse };
    Kind What = Kind::Use;
    // Use: the save in the search, and whether it only begins
    size_t Save = 0;
    bool IsNew = false;
    // for toasts
    std::vector<std::string> Notices;
    // Refuse and Ask: why, for the player; Log has it on one line
    std::string Error, Log;
    // Ask: the saves to pick from, and the one with the focus (-1: not to start)
    AskReason Reason = AskReason::None;
    std::vector<size_t> Choices;
    int Preselected = -1;
    bool OffersNew = false, OffersBackups = false;
    std::string Seen;
    // Use: what to remember once the game starts, and the ROMs whose records of this save end
    std::optional<SaveRecord> Remember;
    std::vector<std::string> TakesOver;
};

SaveDecision DecideSave(const SaveSearch& search, const std::optional<SaveRecord>& own, const std::optional<SaveAnswer>& answer);
// "beside the ROM"
const char* PlaceText(SavePlace place);
// another game may have written this save, by its ROM's path, or an empty string
std::string PossibleOwner(const SaveSearch& search, const std::optional<SaveRecord>& own, const FoundSave& save);
// The save whose backups a game's settings list: the one in use, or one that is empty or gone but has backups.
const FoundSave& SaveWithBackups(const SaveSearch& search, const std::optional<SaveRecord>& own);

struct StateFolders
{
    // new states go to the first; the others have states of this game
    std::vector<std::filesystem::path> Folders;
    std::string Place;
    bool IsSaveFolder = false;
    std::string Notice, Log;
};
StateFolders DecideStates(const SaveSearch& search);

// a start as the command line and the profile have it
struct StartRequest
{
    // --sav and --state-dir, for the command line's game only
    std::filesystem::path SavArg, StateDirArg;
    // a test run: its copy of the save and its states' folder, both in its temporary profile
    std::filesystem::path TestSave, TestStates;
};
struct StartPlan
{
    SaveDecision Save;
    StateFolders States;
    // the file the game gets, and the one it's copied from first
    std::filesystem::path File, CopyFrom;
    // an empty file is made when there's none; otherwise only for a new save, and never over anything
    bool MayMake = false;
};
StartPlan PlanStart(const SaveSearch& search, const std::optional<SaveRecord>& own, const std::optional<SaveAnswer>& answer,
    const StartRequest& request);

}
