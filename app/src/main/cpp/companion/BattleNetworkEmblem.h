#ifndef BATTLENETWORKEMBLEM_H
#define BATTLENETWORKEMBLEM_H

#include <cstddef>
#include <vector>
#include "types.h"

namespace MelonDSAndroid
{

/** The emblem on the top bar of a game's results menu, with the bar's shading beside it. */
class BattleNetworkEmblem
{
public:
    static constexpr int WIDTH = 32;
    static constexpr int HEIGHT = 25;

    /** Where a game has it; the places are offsets in the ROM. */
    struct Format
    {
        // The menu's tiles, of 4 bits a pixel
        melonDS::u32 tiles;
        // The emblem's first entry in the menu's tile map
        melonDS::u32 map;
        // Of the whole menu
        int mapColumns;
        melonDS::u32 colors;
        // A bit for each color that is the emblem's or the bar's; the others are clear
        melonDS::u16 shownColors;
    };

    /** Its WIDTH by HEIGHT pixels as 0xAARRGGBB, or none if [rom] ends before a part of it. */
    static std::vector<melonDS::u32> read(const Format& format, const melonDS::u8* rom, size_t size);
};

}

#endif //BATTLENETWORKEMBLEM_H
