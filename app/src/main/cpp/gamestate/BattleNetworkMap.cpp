#include "BattleNetworkMap.h"

#include <cstring>

#include "NDS.h"
#include "GPU_Shadow2D.h"

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

// The map: width and height in tiles (u8 each), then the offsets of its two layers (u32 each, from here) for BG1 and BG2
static constexpr u32 kMapHeader = 0x0218825C;
static constexpr u32 kLayersOffset = 0xC;
// Engine B's text BG maps: BG1 at 0x1000 and BG2 at 0x2000, both 64x32 tiles, which the game refills around the screen as it scrolls
static constexpr u32 kRingStart = 0x1000;
static constexpr u32 kRingEntries = 64 * 32;
static constexpr u16 kRingControl[2] = {0x4208, 0x4408};
// Any priority, with or without mosaic, and 16 colors (the net) or 256 (the real world)
static constexpr u16 kRingControlMask = 0xDF3C;
// Tile 0 is empty
static constexpr u16 kEmptyEntry = 0;
static constexpr u16 kTileMask = 0x3FF;
// A battle's BG0-2 (any priority): the HUD with the strips, the backdrop, the panels; BG3 has the windows and changes
static constexpr u16 kBattleControl[3] = {0x4010, 0x0208, 0x4408};
static constexpr u16 kBattleControlMask = 0xDFBC;
// The screen covers 33 of the ring's 64 columns, so 15 are left for the left wing and 16 for the right one
static constexpr int kScreenColumns = 33;
static constexpr int kLeftColumns = 15;
static constexpr int kRightColumns = 16;
// What those columns hold for sure, in pixels
static constexpr u32 kWingPixels = 112;

static u32 ringEntry(int layer, int column, int row)
{
    u32 x = column & 63, y = row & 31;
    return layer * kRingEntries + (x >> 5) * 1024 + y * 32 + (x & 31);
}

void BattleNetworkMap::setCart(const u8* rom, u32 romLength)
{
    isKnown.store(rom && romLength >= 0x20 && std::memcmp(rom + 0xC, "A5TE", 4) == 0, std::memory_order_relaxed);
}

bool BattleNetworkMap::readMap(melonDS::NDS* nds)
{
    const melonDS::GPU2D::Unit& unit = nds->GPU.GPU2D_B;
    // All text BGs, BG1 and BG2 on and set up as the overworld has them
    if ((unit.DispCnt & 0x7) != 0 || (unit.DispCnt & 0x600) != 0x600)
        return false;
    for (int layer = 0; layer < 2; layer++)
    {
        if ((unit.BGCnt[1 + layer] & kRingControlMask) != kRingControl[layer] || unit.BGXPos[1 + layer] != unit.BGXPos[1]
            || unit.BGYPos[1 + layer] != unit.BGYPos[1])
            return false;
    }

    const u8* ram = nds->MainRAM;
    const u32 header = kMapHeader & nds->MainRAMMask;
    const int width = ram[header], height = ram[header + 1];
    const u32 layerSize = (u32) (width * height * 2);
    u32 offsets[2];
    std::memcpy(offsets, &ram[header + 4], sizeof(offsets));
    if (width == 0 || height == 0 || offsets[0] != kLayersOffset || offsets[1] != kLayersOffset + layerSize)
        return false;

    auto isOnMap = [&](int column, int row) { return column >= 0 && column < width && row >= 0 && row < height; };
    auto mapEntry = [&](int layer, int column, int row) -> u16
    {
        if (!isOnMap(column, row))
            return kEmptyEntry;
        u16 entry;
        std::memcpy(&entry, &ram[header + offsets[layer] + (row * width + column) * 2], sizeof(entry));
        return entry;
    };

    // The scroll is the screen's middle from the map's middle, but only sure within the ring (512x256): of the places on the map that
    // far apart, the one whose tiles are on the screen is right
    const int scrollX = unit.BGXPos[1] & 0x1FF, scrollY = unit.BGYPos[1] & 0xFF;
    const int ringColumn = scrollX >> 3, ringRow = scrollY >> 3;
    const int rows = (((scrollY & 7) + 191) >> 3) + 1;
    const int maxMisses = 2 * rows * kScreenColumns / 8;
    auto countMisses = [&](int mapColumn, int mapRow)
    {
        int misses = 0;
        for (int row = 0; row < rows; row++)
        {
            for (int layer = 0; layer < 2; layer++)
            {
                for (int column = 0; column < kScreenColumns; column++)
                {
                    u16 shown = nds->GPU.ReadVRAM_BBG<u16>(kRingStart + ringEntry(layer, ringColumn + column, ringRow + row) * 2);
                    misses += isOnMap(mapColumn + column, mapRow + row) ? shown != mapEntry(layer, mapColumn + column, mapRow + row)
                                                                        : (shown & kTileMask) != 0;
                }
            }
            if (misses > maxMisses)
                break;
        }
        return misses;
    };
    const int firstX = ((scrollX + width * 4 - 128) & 0x1FF) - 512, firstY = ((scrollY + height * 4 - 96) & 0xFF) - 256;
    int bestMisses = maxMisses + 1, bestColumn = 0, bestRow = 0;
    for (int y = firstY; y < height * 8; y += 256)
    {
        for (int x = firstX; x < width * 8; x += 512)
        {
            int misses = countMisses(x >> 3, y >> 3);
            if (misses < bestMisses)
            {
                bestMisses = misses;
                bestColumn = x >> 3;
                bestRow = y >> 3;
            }
        }
    }
    // Not the map's picture: another screen with the same layers, or a map that's still being set up
    if (bestMisses > maxMisses)
        return false;

    map.assign(2 * kRingEntries, 0);
    mapSet.assign(2 * kRingEntries, false);
    for (int layer = 0; layer < 2; layer++)
    {
        for (int row = 0; row < rows; row++)
        {
            for (int column = -kLeftColumns; column < kScreenColumns + kRightColumns; column++)
            {
                if (column >= 0 && column < kScreenColumns)
                    continue;
                u32 entry = ringEntry(layer, ringColumn + column, ringRow + row);
                map[entry] = mapEntry(layer, bestColumn + column, bestRow + row);
                mapSet[entry] = true;
            }
        }
    }
    return true;
}

bool BattleNetworkMap::isBattle(const melonDS::NDS* nds)
{
    const melonDS::GPU2D::Unit& unit = nds->GPU.GPU2D_B;
    if ((unit.DispCnt & 0x7) != 0 || (unit.DispCnt & 0x300) != 0x300)
        return false;
    for (int bg = 0; bg < 3; bg++)
    {
        if ((unit.BGCnt[bg] & kBattleControlMask) != kBattleControl[bg])
            return false;
    }
    // BG0 covers the screen's first and last 8 columns with one black tile, as the battle is the GBA's 240 wide
    const u16 strip = nds->GPU.ReadVRAM_BBG<u16>(0);
    for (u32 row = 0; row < 24; row++)
    {
        if (nds->GPU.ReadVRAM_BBG<u16>(row * 64) != strip || nds->GPU.ReadVRAM_BBG<u16>(row * 64 + 62) != strip)
            return false;
    }
    return (strip & kTileMask) != 0;
}

void BattleNetworkMap::apply(melonDS::NDS* nds)
{
    using namespace melonDS::Shadow2D;
    // Engine B draws the top screen in all of these
    if (nds->GPU.ScreenSwap)
        return;

    map.clear();
    mapSet.clear();
    if (readMap(nds))
    {
        // BG0 is the HUD; BG3, the backdrop, is one screen wide and repeats
        static constexpr u32 kModes = WideModes(Wide_Off, Wide_Draw, Wide_Draw, Wide_Draw, Wide_Draw);
        static constexpr u32 kExtents = (kWingPixels << 8) | (kWingPixels << 16) | (0xFFu << 24);
        nds->GPU.SetShadow2DWideB(kModes, kExtents, kExtents, kRingStart, map, mapSet);
    }
    else if (isBattle(nds))
    {
        // Only the backdrop, one screen wide and repeating, goes on; there are no more panels
        static constexpr u32 kModes = WideModes(Wide_Off, Wide_Draw, Wide_Off, Wide_Off, Wide_Draw) | Wide_TrimEdges;
        static constexpr u32 kExtents = 0xFFu << 8;
        nds->GPU.SetShadow2DWideB(kModes, kExtents, kExtents, 0, map, mapSet);
    }
    else if ((nds->GPU.GPU2D_B.DispCnt & 0x1F00) == 0)
    {
        // A plain color, as before a battle: no layer is on
        static constexpr u32 kModes = WideModes(Wide_Off, Wide_Off, Wide_Off, Wide_Off, Wide_Draw);
        nds->GPU.SetShadow2DWideB(kModes, 0, 0, 0, map, mapSet);
    }
}

}
