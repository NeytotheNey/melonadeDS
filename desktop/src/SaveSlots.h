// Nine savestate slots next to the ROM (.ml0 to .ml8, .gba.ml0 to .gba.ml8 for a GBA game), same as the app; screenshots stay per device.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "types.h"

#include "RomFile.h"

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

    // the game: its ROM, the folder for its slots (the ROM's when empty) and the profile for the screenshots
    void SetGame(const std::filesystem::path& rom, RomSystem system, const std::filesystem::path& stateDir, const std::filesystem::path& profileDir);
    void Clear() { Rom.clear(); }
    bool HasGame() const { return !Rom.empty(); }

    // any thread
    std::filesystem::path StatePath(int slot) const;
    std::filesystem::path ScreenshotPath(int slot) const;
    // "Pokemon Platinum.ml0 – .ml8"
    std::string FileNames() const;

    std::vector<Slot> List() const;

    // Builds the slot screenshot from a read-back frame, scaled to 256x384 without sides and margins.
    bool WriteScreenshot(int slot, const std::vector<melonDS::u8>& frame, int width, int height, int topWidth, int topMargin, int nativeLeft,
        int nativeTop) const;
    // a GBA game's slot screenshot, the read-back frame as it is
    bool WriteOneScreenshot(int slot, const std::vector<melonDS::u8>& frame, int width, int height) const;
    void DeleteScreenshot(int slot) const;
    // the slot's state to the recycle bin, and its screenshot deleted
    bool Delete(int slot) const;

private:
    bool WritePicture(int slot, const std::vector<melonDS::u8>& rgba, int width, int height) const;

    // Prefix: the slots' file name without its number, the app's SaveStateFileNames
    std::filesystem::path Rom, Dir, Prefix, ShotDir;
};

// "Slot 3", or "Quick slot" for 0, as the app names them
std::string SlotName(int slot);

}
