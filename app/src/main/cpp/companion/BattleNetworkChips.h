#ifndef BATTLENETWORKCHIPS_H
#define BATTLENETWORKCHIPS_H

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <vector>
#include "types.h"

namespace MelonDSAndroid
{

/** The battle chips of a Mega Man Battle Network game, copied out of the player's ROM, so they stay valid after it; never changes, so any thread. */
class BattleNetworkChips
{
public:
    static constexpr int ICON_WIDTH = 16;
    static constexpr int ICON_HEIGHT = 16;
    static constexpr int PICTURE_WIDTH = 64;
    static constexpr int PICTURE_HEIGHT = 56;

    /** A game's characters besides the space, 0, and the digits, from 1 on. */
    struct Alphabet
    {
        struct Symbol
        {
            // With 0xE5 before it for one of two bytes
            melonDS::u16 code;
            const char* text;
        };

        melonDS::u8 firstCapital;
        melonDS::u8 firstSmall;
        std::span<const Symbol> symbols;
    };

    /** How a game has its chips; the places are offsets in the ROM. */
    struct Format
    {
        // The IDs below it can be a chip in a folder
        int count;
        melonDS::u32 table;
        // Of an entry, whose last 12 bytes are pointers to the icon, the picture and the picture's colors
        melonDS::u32 entrySize;
        // The game shows the damage of a chip that has one of these bits in its entry's kind, or of any chip if there are none
        melonDS::u8 attackKinds;
        melonDS::u32 iconColors;
        // One table for each 256 IDs, which starts with 256 u16, from there to the text of each ID
        std::array<melonDS::u32, 2> names;
        std::array<melonDS::u32, 2> descriptions;
        const Alphabet& alphabet;
    };

    struct Chip
    {
        // In ASCII, the description with line breaks; an ID without a name is no chip
        std::string name;
        std::string description;
        // Empty for none
        std::string damage;
        // Tiles of 4 bits a pixel, all 0 if the ROM has none for the chip
        std::array<melonDS::u8, ICON_WIDTH * ICON_HEIGHT / 2> icon = {};
        std::array<melonDS::u8, PICTURE_WIDTH * PICTURE_HEIGHT / 2> picture = {};
        std::array<melonDS::u16, 16> pictureColors = {};
    };

    /** What is outside of [rom]'s [size] bytes is left empty. */
    BattleNetworkChips(const Format& format, const melonDS::u8* rom, size_t size);

    /** The chip [id], or null for no id of the game's. */
    const Chip* getChip(int id) const { return id >= 0 && id < (int) chips.size() && !chips[id].name.empty() ? &chips[id] : nullptr; }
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
