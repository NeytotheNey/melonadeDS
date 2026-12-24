// A game's nine savestate slots (.ml0 to .ml8), same as the app, in the folders SaveLocations finds; screenshots stay per device.
#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "types.h"

#include "FolderProbe.h"

namespace Frontend
{

class SaveSlots
{
public:
    static constexpr int kCount = 9;

    struct Slot
    {
        int Number = 0;
        bool Exists = false;
        std::filesystem::path File;
        std::filesystem::path Screenshot; // empty when the slot has none
        long long Stamp = 0;               // the state file's write time (newer is larger), so a changed picture is read again
        std::string When;                  // "Nov 20, 2026, 2:03 PM"
    };

    // The game: its ROM, the folder for its slots (the ROM's when empty), the profile for the screenshots, and [others] with states of it.
    // With [probe] no call waits for a folder longer than a second.
    void SetGame(const std::filesystem::path& rom, const std::filesystem::path& stateDir, const std::filesystem::path& profileDir,
        const std::vector<std::filesystem::path>& others = {}, const std::optional<FolderProbe>& probe = std::nullopt);
    void Clear() { Rom.clear(); }
    // UI thread: the states in [folder] aren't looked at while it's away; true when that's news
    bool SetAway(const std::filesystem::path& folder, bool isAway);
    bool IsAway(int slot) const { return PlaceOf(slot).Away; }
    // UI thread
    bool HasState(int slot) const { return List()[(size_t)slot].Exists; }
    bool HasGame() const { return !Rom.empty(); }

    // [rom]'s "Pokemon Platinum.ml3"
    static std::filesystem::path FileName(const std::filesystem::path& rom, int slot);

    // UI thread: the slot's state in the first folder that has one, or where a new one goes
    std::filesystem::path StatePath(int slot) const;
    std::filesystem::path ScreenshotPath(int slot) const;
    const std::filesystem::path& NewStatesFolder() const { return Places[0].Dir; }
    // "Pokemon Platinum.ml0 – .ml8"
    std::string FileNames() const;

    std::vector<Slot> List() const;

    // Builds the slot screenshot from a read-back frame, scaled to 256x384 without sides and margins.
    bool WriteScreenshot(int slot, const std::vector<melonDS::u8>& frame, int width, int height, int topWidth, int topMargin, int nativeLeft,
        int nativeTop) const;
    void DeleteScreenshot(int slot) const;
    // the slot's state to the recycle bin, and its screenshot deleted
    bool Delete(int slot) const;

private:
    // a folder of states, and the one with the pictures of the states in it
    struct Place
    {
        std::filesystem::path Dir, ShotDir;
        // it's gone or doesn't answer; a look can find that out
        mutable bool Away = false;
    };
    struct FileInfo
    {
        bool IsThere = false, IsEmpty = true;
        long long Stamp = 0;
        std::string When;
    };
    using Files = std::array<FileInfo, kCount>;
    static Files LookIn(const std::filesystem::path& folder, const std::filesystem::path& rom);
    Files FilesOf(const Place& place) const;
    const Place& PlaceOf(int slot) const;

    std::filesystem::path Rom;
    // never empty, the one for new states first
    std::vector<Place> Places = std::vector<Place>(1);
    std::optional<FolderProbe> Probe;
};

// "Slot 3", or "Quick slot" for 0, as the app names them
std::string SlotName(int slot);

}
