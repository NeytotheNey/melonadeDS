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

struct StartFiles
{
    SaveSearch Search;
    StartPlan Plan;
    // the copy the game plays on; none with untouched settings, with --sav and in a test run
    std::shared_ptr<WorkingSave> Working;
    // it has a save, so the game doesn't begin a new one
    bool HasData = false;
    // for toasts, before the plan's
    std::vector<std::string> Notices;
    // real saves as the app left them, by a crash or just now: the records may not know yet
    std::vector<KnownSave> LeftAs;
};
struct StartOptions
{
    bool BacksUp = true;
    int Keep = 0;
    // Bytes that have to be free in the profile: room for the working copy, what waits and their temporary files, with the largest saves there are.
    uint64_t NeededRoom = 4 * 1024 * 1024;
};

// Any thread; with untouched settings it does no more than SearchSaves. The plan refuses when a file can't be read, made or written.
StartFiles PrepareStart(SaveQuery query, const StartRequest& request, const std::optional<SaveAnswer>& answer, const StartOptions& options, FolderProbe& probe,
    const SearchWait& wait = {});

// a save in the profile that isn't in its folder yet, for the list in the settings
struct WaitingGame
{
    std::filesystem::path Folder;
    // empty with IsDamaged
    std::string Rom;
    SaveId Target;
    int64_t Time = 0;
    bool IsRomThere = false;
    // another run of the app has it, or a file in it can't be read now
    bool IsBusy = false;
    // the file that says whose it is can't be used
    bool IsDamaged = false;
};
// all but the running game's, whose folder is [playing]; it deletes nothing
std::vector<WaitingGame> ListWaitingGames(const std::filesystem::path& profileDir, FolderProbe& probe, const std::filesystem::path& playing = {});

struct PutResult
{
    // why it didn't work, for the player; empty when the save is there now
    std::string Error;
    SaveContent Content;
};
// The waiting save in [folder] goes where [plan] says, as the player saw it; the save there goes into the save backups first, on the disk.
PutResult PutWaitingSave(const std::filesystem::path& folder, const PutPlan& plan, int keep, FolderProbe& probe);
// Before a restored backup becomes [save]: a kept save that waits for it won't replace it unasked. False when one is in use, so nothing may be restored.
bool AskBeforeReplacing(const std::filesystem::path& profileDir, const std::filesystem::path& save);

}
