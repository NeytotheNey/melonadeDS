// A game's nine savestate slots (.ml0 to .ml8), same as the app, in the folders SaveLocations finds; screenshots stay per device.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "types.h"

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
    void SetGame(const std::filesystem::path& rom, const std::filesystem::path& stateDir, const std::filesystem::path& profileDir,
        const std::vector<std::filesystem::path>& others = {});
    void Clear() { Rom.clear(); }
    // UI thread: the states in [folder] aren't looked at while it's away
    void SetAway(const std::filesystem::path& folder, bool isAway);
    bool IsAway(int slot) const { return PlaceOf(slot).Away; }
    bool HasGame() const { return !Rom.empty(); }

    // [rom]'s "Pokemon Platinum.ml3"
    static std::filesystem::path FileName(const std::filesystem::path& rom, int slot);

    // any thread: the slot's state in the first folder that has one, or where a new one goes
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
        bool Away = false;
    };
    const Place& PlaceOf(int slot) const;

    std::filesystem::path Rom;
    // never empty, the one for new states first
    std::vector<Place> Places = std::vector<Place>(1);
};

// "Slot 3", or "Quick slot" for 0, as the app names them
std::string SlotName(int slot);

}
