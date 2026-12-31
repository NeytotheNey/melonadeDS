#include "BattleNetworkEmblem.h"

#include "BattleNetworkRom.h"

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

static constexpr int TILE_SIZE = 8;
static constexpr u32 TILE_BYTES = 32;
// The emblem starts this far down in its first row of tiles
static constexpr int FIRST_LINE = 2;
// Of a tile map's entry
static constexpr u16 TILE_MASK = 0x3FF;
static constexpr u16 MIRRORED = 0x400;
static constexpr u16 UPSIDE_DOWN = 0x800;

std::vector<u32> BattleNetworkEmblem::read(const Format& format, const u8* rom, size_t size)
{
    const BattleNetworkRom source = { rom, size };
    std::array<u16, 16> colors;
    if (!source.has(format.colors, sizeof(colors)))
        return {};
    source.read(format.colors, colors);
    const std::array<u32, 16> argb = convertPalette(colors);

    std::vector<u32> pixels(WIDTH * HEIGHT);
    for (int i = 0; i < WIDTH * HEIGHT; i++)
    {
        const int x = i % WIDTH, y = i / WIDTH + FIRST_LINE;
        const u32 place = format.map + (y / TILE_SIZE * format.mapColumns + x / TILE_SIZE) * sizeof(u16);
        const u16 entry = source.get<u16>(place, 0);
        const int column = entry & MIRRORED ? TILE_SIZE - 1 - x % TILE_SIZE : x % TILE_SIZE;
        const int line = entry & UPSIDE_DOWN ? TILE_SIZE - 1 - y % TILE_SIZE : y % TILE_SIZE;
        const u32 pair = format.tiles + (entry & TILE_MASK) * TILE_BYTES + line * TILE_SIZE / 2 + column / 2;
        if (!source.has(place, sizeof(u16)) || !source.has(pair, 1))
            return {};
        const int color = column & 1 ? rom[pair] >> 4 : rom[pair] & 0xF;
        pixels[i] = format.shownColors >> color & 1 ? argb[color] : 0;
    }
    return pixels;
}

}
