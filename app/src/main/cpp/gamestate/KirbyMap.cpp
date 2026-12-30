#include "KirbyMap.h"

#include <cstring>

#include "NDS.h"
#include "GPU_Shadow2D.h"

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

// The shown level's description in main RAM
static constexpr u32 kLevelInfo = 0x0209F340;
// Engine A's text BGs: BG1 is the level (map at 0), BG2 the background (map at 0x1000), both 64x32 tiles of 256 colors
static constexpr u16 kRingControl[2] = {0x60A0, 0x42B0};
// Any priority, with or without mosaic
static constexpr u16 kRingControlMask = 0xFFBC;

void KirbyMap::setCart(const u8* rom, u32 romLength)
{
    isKnown.store(rom && romLength >= 0x20 && std::memcmp(rom + 0xC, "YKWE", 4) == 0, std::memory_order_relaxed);
}

std::optional<LookLimits> KirbyMap::apply(melonDS::NDS* nds)
{
    using namespace melonDS::Shadow2D;
    const melonDS::GPU2D::Unit& unit = nds->GPU.GPU2D_A;
    // Engine A on the top screen, all text BGs, no 3D, BG1 and BG2 on, the maps at the start of its VRAM
    if (!nds->GPU.ScreenSwap || (unit.DispCnt & 0x3800060F) != 0x600)
        return {};
    KirbyRing::Screen screen;
    for (int layer = 0; layer < 2; layer++)
    {
        if ((unit.BGCnt[1 + layer] & kRingControlMask) != kRingControl[layer])
            return {};
        screen.scrollX[layer] = unit.BGXPos[1 + layer];
        screen.scrollY[layer] = unit.BGYPos[1 + layer];
    }

    u16 ring[2 * KirbyRing::kEntries];
    for (u32 i = 0; i < 2 * KirbyRing::kEntries; i++)
        ring[i] = nds->GPU.ReadVRAM_ABG<u16>(i * 2);
    screen.ring = ring;
    if (!KirbyRing::fill(nds->MainRAM, nds->MainRAMMask + 1, kLevelInfo, screen, wings))
        return {};

    static constexpr u32 kModes = WideModes(Wide_Off, Wide_Draw, Wide_Draw, Wide_Off, Wide_Draw);
    const u32 left = ((u32) wings.left[0] << 8) | ((u32) wings.left[1] << 16);
    const u32 right = ((u32) wings.right[0] << 8) | ((u32) wings.right[1] << 16);
    nds->GPU.SetShadow2DWideMap(0, kModes, left, right, 0, wings.map, wings.mapSet);
    // Both layers end together
    return LookLimits { wings.left[0], wings.right[0], 0 };
}

}
