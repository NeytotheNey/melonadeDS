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
    // the contents that were brought back, by their real saves, for the game's record
    std::vector<KnownSave> BroughtBack;
};
struct StartOptions
{
    bool BacksUp = true;
    int Keep = 0;
};

// Any thread; with untouched settings it does no more than SearchSaves. The plan refuses when a file can't be read, made or written.
StartFiles PrepareStart(SaveQuery query, const StartRequest& request, const std::optional<SaveAnswer>& answer, const StartOptions& options, FolderProbe& probe,
    const SearchWait& wait = {});

// a save in the profile that isn't in its folder yet, for the list in the settings
struct WaitingGame
{
    std::string Rom;
    SaveId Target;
    int64_t Time = 0;
};
std::vector<WaitingGame> ListWaitingGames(const std::filesystem::path& profileDir);

}
