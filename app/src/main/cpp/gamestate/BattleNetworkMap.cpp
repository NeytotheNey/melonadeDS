#include "BattleNetworkMap.h"

#include <cstring>

#include "BattleNetworkRing.h"
#include "NDS.h"
#include "GPU_Shadow2D.h"

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

// The overworld's map in main RAM, for BG1 and BG2
static constexpr u32 kMapHeader = 0x0218825C;
// Engine B's text BG maps: BG1 at 0x1000 and BG2 at 0x2000, both 64x32 tiles, which the game refills around the screen as it scrolls
static constexpr u32 kRingStart = 0x1000;
static constexpr u16 kRingControl[2] = {0x4208, 0x4408};
// Any priority, with or without mosaic, and 16 colors (the net) or 256 (the real world)
static constexpr u16 kRingControlMask = 0xDF3C;
// A battle's BG0-2 (any priority): the HUD with the strips, the backdrop, the panels; BG3 has the windows and changes
static constexpr u16 kBattleControl[3] = {0x4010, 0x0208, 0x4408};
static constexpr u16 kBattleControlMask = 0xDFBC;
// Where a battle's BG0 has its 16-color tiles
static constexpr u32 kBattleTiles = 0x10000;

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

    u16 ring[2 * BattleNetworkRing::kEntries];
    for (u32 i = 0; i < 2 * BattleNetworkRing::kEntries; i++)
        ring[i] = nds->GPU.ReadVRAM_BBG<u16>(kRingStart + i * 2);
    return BattleNetworkRing::fill(nds->MainRAM, kMapHeader & nds->MainRAMMask, ring, unit.BGXPos[1], unit.BGYPos[1], map, mapSet);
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
    // BG0 covers the screen's first and last 8 columns with one solid tile, as the battle is the GBA's 240 wide
    if ((unit.BGXPos[0] & 0x1FF) != 0 || (unit.BGYPos[0] & 0xFF) != 0)
        return false;
    const u16 strip = nds->GPU.ReadVRAM_BBG<u16>(0);
    for (u32 row = 0; row < 24; row++)
    {
        if (nds->GPU.ReadVRAM_BBG<u16>(row * 64) != strip || nds->GPU.ReadVRAM_BBG<u16>(row * 64 + 62) != strip)
            return false;
    }
    for (u32 i = 0; i < 32; i++)
    {
        u8 pixels = nds->GPU.ReadVRAM_BBG<u8>(kBattleTiles + (strip & 0x3FF) * 32 + i);
        if ((pixels & 0xF) == 0 || (pixels >> 4) == 0)
            return false;
    }
    return true;
}

std::optional<LookLimits> BattleNetworkMap::apply(melonDS::NDS* nds)
{
    using namespace melonDS::Shadow2D;
    // Engine B draws the top screen in all of these
    if (nds->GPU.ScreenSwap)
        return {};

    map.clear();
    mapSet.clear();
    if (readMap(nds))
    {
        // BG0 is the HUD; BG3, the backdrop, is one screen wide and repeats
        static constexpr u32 kModes = WideModes(Wide_Off, Wide_Draw, Wide_Draw, Wide_Draw, Wide_Draw);
        static constexpr u32 kExtents = ((u32) BattleNetworkRing::kWingPixels << 8) | ((u32) BattleNetworkRing::kWingPixels << 16) | (0xFFu << 24);
        nds->GPU.SetShadow2DWideMap(1, kModes, kExtents, kExtents, kRingStart, map, mapSet);
        return LookLimits { BattleNetworkRing::kWingPixels, BattleNetworkRing::kWingPixels, 0 };
    }
    // The rest goes on past the columns, but not past the rows
    static constexpr LookLimits kNoRows = { .rows = 0 };
    if (isBattle(nds))
    {
        // Only the backdrop, one screen wide and repeating, goes on; there are no more panels
        static constexpr u32 kModes = WideModes(Wide_Off, Wide_Draw, Wide_Off, Wide_Off, Wide_Draw) | Wide_TrimEdges;
        static constexpr u32 kExtents = 0xFFu << 8;
        nds->GPU.SetShadow2DWideMap(1, kModes, kExtents, kExtents, 0, map, mapSet);
        return kNoRows;
    }
    if ((nds->GPU.GPU2D_B.DispCnt & 0x1F00) == 0)
    {
        // A plain color, as before a battle: no layer is on
        static constexpr u32 kModes = WideModes(Wide_Off, Wide_Off, Wide_Off, Wide_Off, Wide_Draw);
        nds->GPU.SetShadow2DWideMap(1, kModes, 0, 0, 0, map, mapSet);
        return kNoRows;
    }
    return {};
}

}
