#include "BattleNetworkMenuArt.h"

#include <algorithm>
#include "BattleNetworkRom.h"

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

static constexpr int TILE_SIZE = 8;
static constexpr u32 TILE_BYTES = 32;
// Of a tile map's entry
static constexpr u16 TILE_MASK = 0x3FF;
static constexpr u16 MIRRORED = 0x400;
static constexpr u16 UPSIDE_DOWN = 0x800;

// Empty if a part of it is outside the ROM
static std::vector<u32> readPiece(const BattleNetworkRom& rom, const BattleNetworkMenuArt::Format& format, const BattleNetworkMenuArt::Place& piece, const std::array<u32, 16>& argb)
{
    std::vector<u32> pixels(piece.width * piece.height);
    for (int i = 0; i < (int) pixels.size(); i++)
    {
        const int x = piece.x + i % piece.width, y = piece.y + i / piece.width;
        const u32 place = piece.map + (y / TILE_SIZE * format.mapColumns + x / TILE_SIZE) * sizeof(u16);
        const u16 entry = rom.get<u16>(place, 0);
        const int column = entry & MIRRORED ? TILE_SIZE - 1 - x % TILE_SIZE : x % TILE_SIZE;
        const int line = entry & UPSIDE_DOWN ? TILE_SIZE - 1 - y % TILE_SIZE : y % TILE_SIZE;
        const u32 pair = format.tiles + (entry & TILE_MASK) * TILE_BYTES + line * TILE_SIZE / 2 + column / 2;
        if (!rom.has(place, sizeof(u16)) || !rom.has(pair, 1))
            return {};
        const int color = column & 1 ? rom.data[pair] >> 4 : rom.data[pair] & 0xF;
        pixels[i] = piece.shownColors >> color & 1 ? argb[color] : 0;
    }
    return pixels;
}

BattleNetworkMenuArt::BattleNetworkMenuArt(const Format& format, const u8* rom, size_t size)
{
    const BattleNetworkRom source = { rom, size };
    std::array<u16, 16> colors;
    if (!source.has(format.colors, sizeof(colors)))
        return;
    source.read(format.colors, colors);
    const std::array<u32, 16> argb = convertPalette(colors);
    for (int piece = 0; piece < PIECE_COUNT; piece++)
        pieces[piece] = readPiece(source, format, format.places[piece], argb);
}

bool BattleNetworkMenuArt::draw(int piece, u32* pixels, size_t size) const
{
    if (piece < 0 || piece >= PIECE_COUNT || pieces[piece].empty() || size != pieces[piece].size())
        return false;
    std::copy(pieces[piece].begin(), pieces[piece].end(), pixels);
    return true;
}

}
