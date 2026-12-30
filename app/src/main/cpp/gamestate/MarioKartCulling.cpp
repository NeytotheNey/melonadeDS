#include "MarioKartCulling.h"

#include <array>
#include <cstring>

#include "NDS.h"

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u32;

using Code = std::array<u32, 4>;

// The game unpacks its code in place from the top down, and copies from what it already unpacked. This word is finished last,
// so with it there no changed code gets copied.
static constexpr u32 kLastUnpackedAddress = 0x02004000;
static constexpr u32 kLastUnpackedWord = 0xE585001C;

// Where the camera's update passes near and far to the function that builds the planes objects are checked against.
// The projection reads its own copy afterwards, so the picture stays the same.
static constexpr u32 kCodeAddress = 0x02077214;
// ldr r2, [r4, #0x70]; str r2, [sp]; ldr r2, [r4, #0x74]; str r2, [sp, #4]
static constexpr Code kGameCode = {0xE5942070, 0xE58D2000, 0xE5942074, 0xE58D2004};
// add ip, r4, #0x70; ldm ip, {r2, r3}; asr r2, r2, #1; stm sp, {r2, r3}
// The side planes come from edge / near, so half of near checks a view twice as wide and high. r3 is loaded again after this.
static constexpr Code kDoubleViewCode = {0xE284C070, 0xE89C000C, 0xE1A020C2, 0xE88D000C};
// The same with asr r2, r2, #2: four times
static constexpr Code kQuadrupleViewCode = {0xE284C070, 0xE89C000C, 0xE1A02142, 0xE88D000C};

void MarioKartCulling::setCart(const u8* rom, u32 romLength)
{
    isKnown.store(rom && romLength >= 0x20 && std::memcmp(rom + 0xC, "AMCE", 4) == 0, std::memory_order_relaxed);
}

void MarioKartCulling::apply(melonDS::NDS* nds) const
{
    if (!isKnown.load(std::memory_order_relaxed) || nds->ARM9Read32(kLastUnpackedAddress) != kLastUnpackedWord)
        return;

    Code code;
    for (u32 i = 0; i < code.size(); i++)
        code[i] = nds->ARM9Read32(kCodeAddress + i * 4);
    // A ROM hack that changed it
    if (code != kGameCode && code != kDoubleViewCode && code != kQuadrupleViewCode)
        return;

    const int width = nds->GPU.GPU3D.GetViewWidth();
    const int height = 192 + 2 * nds->GPU.GPU3D.GetViewMargin();
    const Code& wanted = width <= 256 && height <= 192 ? kGameCode
        : width <= 2 * 256 && height <= 2 * 192 ? kDoubleViewCode
        : kQuadrupleViewCode;
    if (code == wanted)
        return;
    // Through the bus, so that the JIT drops what it compiled from here
    for (u32 i = 0; i < wanted.size(); i++)
        nds->ARM9Write32(kCodeAddress + i * 4, wanted[i]);
}

}
