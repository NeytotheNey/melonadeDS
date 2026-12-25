// Which save a game starts with, and where its savestates go: the rules, on what SaveSearch found; no files and no UI.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Frontend
{

// a save's content, by its size and hash; an empty or missing one is all 0, and one with the same byte everywhere has that as its hash
struct SaveContent
{
    uint64_t Size = 0, Hash = 0;
    bool operator==(const SaveContent&) const = default;
    bool IsBlank() const { return Size > 0 && Hash < 256; }
};
// [content] becomes the last of [contents], which are the newest ones a game had, the oldest first and each once
void AddContent(std::vector<SaveContent>& contents, const SaveContent& content);

// a save by its path (UTF-8) and its folder's place on its drive (PlaceInFileSystem), empty when that isn't known
struct SaveId
{
    std::string File, Place;
    bool operator==(const SaveId&) const = default;
    // the same path on another drive is another save
#ifdef _WIN32
    bool Is(const SaveId& other) const;
#else
    bool Is(const SaveId& other) const { return File == other.File && (Place == other.Place || Place.empty() || other.Place.empty()); }
#endif
};

struct KnownSave
{
    SaveId Id;
    SaveContent Content;
};

// What the app remembers per game, in library.db: the save it used last, as the game left it, and the saves there were at that time.
struct SaveRecord
{
    SaveId Used;
    SaveContent Left;
    // the save's file time then, in seconds since 1970, 0 when it isn't known
    int64_t LeftTime = 0;
    // what the game had before that
    std::vector<SaveContent> Earlier;
    // the save had something in it; a game's first one is empty until the game saves
    bool HadData = false;
    std::vector<KnownSave> Known;
    // what the last toast about the save in use was for, so it's told once
    std::string Told;
    // another game goes on with this save since, as the player said there
    bool IsTaken = false;
    // the ROM's file, to know it again when it's moved (RomPrintOf)
    uint64_t RomPrint = 0;
};

// The app itself left [save] with its content, after the ones [before]; false when [record] is about another save.
bool NoteContent(SaveRecord& record, const KnownSave& save, int64_t time, const std::vector<SaveContent>& before = {});

enum class SavePlace { Beside, SaveFolder, Earlier };
enum class SaveState { Unreachable, Nothing, Empty, Data };

struct FoundSave
{
    SaveId Id;
    // other paths to the same file, through links
    std::vector<SaveId> Aliases;
    SavePlace Where = SavePlace::Beside;
    SaveState State = SaveState::Nothing;
    // why it's Unreachable, after "The save folder ..." or, for a file, "The save ..."
    std::string Problem;
    // its name has other capitals than the ROM's
    bool IsOtherSpelling = false;
    SaveContent Content;
    int64_t Time = 0; // seconds since 1970
    bool HasBackups = false;

    bool Is(const SaveId& save) const
    {
        return Id.Is(save) || std::any_of(Aliases.begin(), Aliases.end(), [&](const SaveId& alias) { return alias.Is(save); });
    }
};

// another game with this save name
struct OtherGame
{
    // Moved: the file is gone from there and is the ROM that starts now; Unknown: its folder doesn't answer
    enum class Status { There, Gone, Moved, Unknown };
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

// What this game saved in an earlier run, and what isn't in its real save yet (WorkingSave.h).
struct WaitingSave
{
    // Its folder is away, it can't be written there, the real save was changed, or the game goes on with another save by now.
    enum class Why { Away, Failed, Changed, Other };
    std::filesystem::path Folder;
    SaveId Target;
    Why Reason = Why::Away;
    SaveContent Content;
    int64_t Time = 0;
    // what the app last found or left in the real save
    SaveContent Base;
    // its own place is no good now, so only the one the settings name can get it
    bool IsStuck() const { return Reason == Why::Away || Reason == Why::Failed; }
};

struct SaveSearch
{
    std::string Rom;
    // a save folder is or was set; else the save is beside the ROM unseen, and nothing is asked or remembered
    bool IsTouched = false;
    // the place the settings name first, then the search's order; never empty
    std::vector<FoundSave> Saves;
    std::vector<OtherGame> Others;
    // each one's real save is among Saves
    std::vector<WaitingSave> Waiting;
    // where new states go first
    std::vector<FoundStates> States;
    uint64_t RomPrint = 0;
    // how many save backups a game keeps
    int Keep = 0;
};

enum class AskReason { None, Waiting, Several, LastAway, LastGone, LastEmpty, LastOlder, HasBackups, FolderAway, MaybeAnothers };

// the player's pick, for the search it was asked about
struct SaveAnswer
{
    // empty: a new save
    SaveId Picked;
    // or the one that waits in this folder of the profile
    std::filesystem::path Waiting;
    std::string Seen;
};

struct SaveDecision
{
    enum class Kind { Use, Ask, Refuse };
    Kind What = Kind::Use;
    // Use: the save in the search, and whether it only begins
    size_t Save = 0;
    bool IsNew = false;
    // Use: the waiting save in the search that replaces [Save] first, and the ones that go to its backups instead
    std::optional<size_t> Waiting;
    std::vector<size_t> Outdone;
    // for toasts, the one about the save last
    std::vector<std::string> Notices;
    // Refuse and Ask: why, for the player; Log has it on one line
    std::string Error, Log;
    // Ask: the saves to pick from, and the one with the focus (-1: not to start)
    AskReason Reason = AskReason::None;
    struct Choice
    {
        // in the search's Saves; with [Waiting], the place that one in the search's Waiting goes to
        size_t Save = 0;
        std::optional<size_t> Waiting;
    };
    std::vector<Choice> Choices;
    int Preselected = -1;
    bool OffersNew = false, OffersBackups = false;
    std::string Seen;
    // Use: what to remember
    std::optional<SaveRecord> Remember;
};

SaveDecision DecideSave(const SaveSearch& search, const std::optional<SaveRecord>& own, const std::optional<SaveAnswer>& answer);
// Where a waiting save can be put when its own place is no good: the place the settings name.
struct PutPlan
{
    // why it can't, for the player; empty when it can
    std::string Problem;
    SaveId Target;
    SavePlace Where = SavePlace::Beside;
    // the save that's there now and goes to the save backups first; Size 0 without one
    SaveContent There;
    int64_t Time = 0;
};
PutPlan PlanPut(const SaveSearch& search, const std::optional<SaveRecord>& own);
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
