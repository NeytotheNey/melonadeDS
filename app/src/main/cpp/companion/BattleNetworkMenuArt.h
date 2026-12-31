#ifndef BATTLENETWORKMENUART_H
#define BATTLENETWORKMENUART_H

#include <array>
#include <cstddef>
#include <vector>
#include "types.h"

namespace MelonDSAndroid
{

/** Pieces of the frame around a game's results menu, copied out of the player's ROM. */
class BattleNetworkMenuArt
{
public:
    /** The emblem on the top bar with the bar's shading beside it, and the eight lines that each side repeats; as in BattleNetworkReader.kt. */
    enum Piece { EMBLEM, LEFT_SIDE, RIGHT_SIDE, PIECE_COUNT };

    struct Place
    {
        // An entry in the menu's tile map, and from there to the first pixel
        melonDS::u32 map;
        int x;
        int y;
        int width;
        int height;
        // A bit for each color that is the piece's; the others are clear
        melonDS::u16 shownColors;
    };

    /** Where a game has them; tiles, maps and colors are offsets in the ROM. */
    struct Format
    {
        // The menu's tiles, of 4 bits a pixel
        melonDS::u32 tiles;
        // Of the whole menu's tile map
        int mapColumns;
        melonDS::u32 colors;
        std::array<Place, PIECE_COUNT> places;
    };

    /** Without any piece, as for a game whose companion has another look. */
    BattleNetworkMenuArt() = default;
    /** A piece that [rom] ends before a part of is left out. */
    BattleNetworkMenuArt(const Format& format, const melonDS::u8* rom, size_t size);

    /** Draws a [piece] as 0xAARRGGBB; false for none or another [size]. */
    bool draw(int piece, melonDS::u32* pixels, size_t size) const;

private:
    std::array<std::vector<melonDS::u32>, PIECE_COUNT> pieces;
};

}

#endif //BATTLENETWORKMENUART_H
