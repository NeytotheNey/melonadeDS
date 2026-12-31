#ifndef BATTLENETWORKCHIPS_H
#define BATTLENETWORKCHIPS_H

#include <array>
#include <cstddef>
#include <string>
#include <vector>
#include "types.h"

namespace MelonDSAndroid
{

/** The battle chips of a Mega Man Battle Network game, copied out of the player's ROM, so they stay valid after it; never changes, so any thread. */
class BattleNetworkChips
{
public:
    static constexpr int CHIPS = 240;
    static constexpr int ICON_WIDTH = 16;
    static constexpr int ICON_HEIGHT = 16;
    static constexpr int PICTURE_WIDTH = 64;
    static constexpr int PICTURE_HEIGHT = 56;

    /** Offsets in the ROM. */
    struct Addresses
    {
        melonDS::u32 table;
        melonDS::u32 iconColors;
        // Each starts with 256 u16, from here to the text of each ID
        melonDS::u32 names;
        melonDS::u32 descriptions;
    };

    struct Chip
    {
        // In ASCII, the description with line breaks
        std::string name;
        std::string description;
        // 0 for none
        int damage = 0;
        // Tiles of 4 bits a pixel, all 0 if the ROM has none for the chip
        std::array<melonDS::u8, ICON_WIDTH * ICON_HEIGHT / 2> icon = {};
        std::array<melonDS::u8, PICTURE_WIDTH * PICTURE_HEIGHT / 2> picture = {};
        std::array<melonDS::u16, 16> pictureColors = {};
    };

    /** What is outside of [rom]'s [size] bytes is left empty. */
    BattleNetworkChips(const Addresses& addresses, const melonDS::u8* rom, size_t size);

    /** The chip [id], or null for no id of the game's. */
    const Chip* getChip(int id) const { return id >= 0 && id < CHIPS ? &chips[id] : nullptr; }
    /** Draws the chip [id]'s icon, ICON_WIDTH by ICON_HEIGHT pixels, as 0xAARRGGBB; false for no such chip or another [size]. */
    bool drawIcon(int id, melonDS::u32* pixels, size_t size) const;
    /** As drawIcon(), its picture of PICTURE_WIDTH by PICTURE_HEIGHT pixels. */
    bool drawPicture(int id, melonDS::u32* pixels, size_t size) const;

private:
    std::vector<Chip> chips;
    std::array<melonDS::u16, 16> iconColors = {};
};

}

#endif //BATTLENETWORKCHIPS_H
