// The work before a game starts with a save folder: what waits is brought back, a save is picked, and the game's working copy is made of it.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "FolderProbe.h"
#include "SaveDecision.h"
#include "SaveSearch.h"
#include "WorkingSave.h"

namespace Frontend
{

class LibraryDb;

struct StartFiles
{
    SaveSearch Search;
    // its Remember is stored already
    StartPlan Plan;
    // the copy the game plays on; none with untouched settings, with --sav and in a test run
    std::shared_ptr<WorkingSave> Working;
    // for toasts, before the plan's
    std::vector<std::string> Notices;
};
struct StartOptions
{
    bool BacksUp = true;
    int Keep = 0;
    // Bytes that have to be free in the profile: room for the working copy, what waits and their temporary files, with the largest saves there are.
    uint64_t NeededRoom = 4 * 1024 * 1024;
    // false with a save folder of this run only, which no record tells of
    bool IsRemembered = true;
};

// Any thread; with untouched settings it does no more than SearchSaves. The plan refuses when a file or a record can't be read, made or written.
StartFiles PrepareStart(SaveQuery query, const StartRequest& request, const std::optional<SaveAnswer>& answer, const StartOptions& options, LibraryDb& records,
    FolderProbe& probe, const SearchWait& wait = {});

// a save in the profile that isn't in its folder yet, for the list in the settings
struct WaitingGame
{
    std::filesystem::path Folder;
    // the other fields only tell something without one, but for the game with InUse
    KeptProblem Problem = KeptProblem::None;
    std::string Rom;
    SaveId Target;
    int64_t Time = 0;
    bool IsRomThere = false;
};
// all but the running game's, whose folder is [playing]; it only reads
std::vector<WaitingGame> ListWaitingGames(const std::filesystem::path& profileDir, FolderProbe& probe, const std::filesystem::path& playing = {});

// The waiting save in [folder] goes where [plan] says, as the player saw it, and its game goes on with it there: why it didn't work, or nothing.
std::string PutWaitingSave(const std::filesystem::path& folder, const PutPlan& plan, int keep, LibraryDb& records, FolderProbe& probe);
// Before a restored backup becomes [save]: a kept save that waits for it won't replace it unasked. False when that can't be made sure of.
bool AskBeforeReplacing(const std::filesystem::path& profileDir, const std::filesystem::path& save, int keep, LibraryDb& records);

}
