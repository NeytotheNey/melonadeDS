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
    // Engine B on the top screen, all text BGs, BG1 and BG2 on and set up as the overworld has them
    if (nds->GPU.ScreenSwap || (unit.DispCnt & 0x7) != 0 || (unit.DispCnt & 0x600) != 0x600)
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

    // The scroll is the screen's middle from the map's middle; X keeps only 9 bits, so of the maps 512 pixels apart the screen's own is right
    const int scrollX = unit.BGXPos[1] & 0x1FF, scrollY = (melonDS::s16) unit.BGYPos[1];
    const int ringColumn = scrollX >> 3, ringRow = scrollY >> 3;
    const int lastRow = (scrollY + 191) >> 3;
    const int mapRow = ringRow + (height * 4 - 96) / 8;
    int bestScore = 0, bestColumn = 0;
    bool isMap = false;
    for (int x = scrollX - 1024; x <= scrollX + 512; x += 512)
    {
        int mapColumn = (x + width * 4 - 128) >> 3;
        if (mapColumn + kScreenColumns <= 0 || mapColumn >= width)
            continue;
        int matches = 0, cells = 0;
        for (int layer = 0; layer < 2; layer++)
        {
            for (int row = 0; row <= lastRow - ringRow; row++)
            {
                for (int column = 0; column < kScreenColumns; column++)
                {
                    if (!isOnMap(mapColumn + column, mapRow + row))
                        continue;
                    u32 address = kRingStart + ringEntry(layer, ringColumn + column, ringRow + row) * 2;
                    matches += nds->GPU.ReadVRAM_BBG<u16>(address) == mapEntry(layer, mapColumn + column, mapRow + row);
                    cells++;
                }
            }
        }
        int score = matches * 2 - cells;
        if (score > bestScore)
        {
            bestScore = score;
            bestColumn = mapColumn;
            isMap = matches * 8 >= cells * 7;
        }
    }
    // Not the map's picture: another screen with the same layers, or a map that's still being set up
    if (!isMap)
        return false;

    map.assign(2 * kRingEntries, 0);
    mapSet.assign(2 * kRingEntries, false);
    for (int layer = 0; layer < 2; layer++)
    {
        for (int row = 0; row <= lastRow - ringRow; row++)
        {
            for (int column = -kLeftColumns; column < kScreenColumns + kRightColumns; column++)
            {
                if (column >= 0 && column < kScreenColumns)
                    continue;
                u32 entry = ringEntry(layer, ringColumn + column, ringRow + row);
                map[entry] = mapEntry(layer, bestColumn + column, mapRow + row);
                mapSet[entry] = true;
            }
        }
    }
    return true;
}

void BattleNetworkMap::apply(melonDS::NDS* nds)
{
    using namespace melonDS::Shadow2D;
    if (!readMap(nds))
        return;
    // BG0 is the HUD; BG3, the backdrop, is one screen wide and repeats
    static constexpr u32 kModes = WideModes(Wide_Off, Wide_Draw, Wide_Draw, Wide_Draw, Wide_Draw);
    static constexpr u32 kExtents = (kWingPixels << 8) | (kWingPixels << 16) | (0xFFu << 24);
    nds->GPU.SetShadow2DWideB(kModes, kExtents, kExtents, kRingStart, map, mapSet);
}

}
