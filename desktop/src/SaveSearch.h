// Looks for a game's saves and savestates in every folder they can be in, each folder on its own thread; it changes no file.
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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
        std::optional<SaveRecord> Record;
    };
    // the games with the ROM's save name that the library, the recent games and the records have
    std::vector<Namesake> Namesakes;
    // what earlier runs couldn't bring back
    std::vector<WaitingSave> Waiting;
    // the running game's working copy, which isn't one of those
    std::filesystem::path Playing;
};

// a wait that isn't the player's: 2 seconds, and on to 20 for a folder that the start depends on
struct SearchWait
{
    std::function<void()> OnSlow;
    std::shared_ptr<std::atomic<bool>> IsCancelled;
};

// What tells a ROM's file from others, also after it was moved, copied or renamed: its size and parts of it. 0 when it can't be read.
uint64_t RomPrintOf(const std::filesystem::path& file);

// a save folder is or was set, the game has a record from one, or a save waits; else the save is beside the ROM as it always was
bool IsTouched(const SaveQuery& query);

// Any thread. When nothing is touched it only looks where states of an "Internal" location are.
SaveSearch SearchSaves(const SaveQuery& query, FolderProbe& probe, const SearchWait& wait = {});

}
