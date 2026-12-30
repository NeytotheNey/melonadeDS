#include "WideCulling.h"

#include <cstring>

#include "NDS.h"

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u32;

static constexpr u32 kMaxWords = 4;

// One instruction of the game. The bits in viewBits depend on the view; the rest of the changed instruction doesn't.
struct Word
{
    u32 address;
    u32 own;
    u32 changed;
    u32 viewBits;
};

struct WideCulling::Game
{
    char code[5];
    // The games unpack their code in place from the top down, and copy from what they already unpacked. This word is finished
    // last, so with it there no changed instruction gets copied.
    u32 lastUnpackedAddress;
    u32 lastUnpackedWord;
    u32 wordCount;
    Word words[kMaxWords];
    // The view bits of words[index]
    u32 (*getViewBits)(u32 index, u32 width, u32 height);
};

// The 12 bits of an ARM "mov rd, #value", which has 8 significant bits: the next higher value that fits.
static u32 encodeImmediate(u32 value)
{
    u32 shift = 0;
    while (((value + (1u << shift) - 1) >> shift) > 0xFF)
        shift += 2;
    u32 rotation = ((32 - shift) / 2) & 0xF;
    return (rotation << 8) | ((value + (1u << shift) - 1) >> shift);
}

// Half of near checks a view twice as wide and high, a quarter one four times.
static u32 getMarioKartBits(u32 index, u32 width, u32 height)
{
    if (index != 2)
        return 0;
    u32 shift = width <= 2 * 256 && height <= 2 * 192 ? 1 : 2;
    return shift << 7;
}

// Near and the aspect ratio, 0x1000 and 0x1555 (4:3) at 256x192. The top edge is near * tan and the side edge is top * aspect.
static u32 getMario64Bits(u32 index, u32 width, u32 height)
{
    if (index == 0)
        return encodeImmediate((0x1000 * height + 191) / 192);
    return encodeImmediate((0x1000 * width + height - 1) / height);
}

static constexpr WideCulling::Game kGames[] = {
    // Mario Kart DS: where the camera's update passes near and far to the function that builds the planes objects are checked
    // against, from edge / near. The projection reads its own copy afterwards, so the picture stays the same.
    // From ldr r2, [r4, #0x70]; str r2, [sp]; ldr r2, [r4, #0x74]; str r2, [sp, #4]
    // to add ip, r4, #0x70; ldm ip, {r2, r3}; asr r2, r2, #shift; stm sp, {r2, r3}. r3 is loaded again after this.
    {"AMCE", 0x02004000, 0xE585001C, 4, {
        {0x02077214, 0xE5942070, 0xE284C070, 0},
        {0x02077218, 0xE58D2000, 0xE89C000C, 0},
        {0x0207721C, 0xE5942074, 0xE1A02042, 0xF80},
        {0x02077220, 0xE58D2004, 0xE88D000C, 0},
    }, getMarioKartBits},
    // Super Mario 64 DS (Rev 1): the function that builds the planes, which the projection doesn't use.
    // From ldr r2, [r4, #0x50] and ldr r0, [r4, #0x4c] to mov r2, #near and mov r0, #aspect
    {"ASME", 0x02008000, 0xE8BD4070, 2, {
        {0x02015524, 0xE5942050, 0xE3A02000, 0xFFF},
        {0x02015540, 0xE594004C, 0xE3A00000, 0xFFF},
    }, getMario64Bits},
};

void WideCulling::setCart(const u8* rom, u32 romLength)
{
    const Game* known = nullptr;
    for (const Game& candidate : kGames)
    {
        if (rom && romLength >= 0x20 && std::memcmp(rom + 0xC, candidate.code, 4) == 0)
            known = &candidate;
    }
    game.store(known, std::memory_order_relaxed);
}

void WideCulling::apply(melonDS::NDS* nds) const
{
    const Game* known = game.load(std::memory_order_relaxed);
    if (!known || nds->ARM9Read32(known->lastUnpackedAddress) != known->lastUnpackedWord)
        return;

    u32 current[kMaxWords];
    for (u32 i = 0; i < known->wordCount; i++)
    {
        const Word& word = known->words[i];
        current[i] = nds->ARM9Read32(word.address);
        // Another revision, or a ROM hack that changed it
        if (current[i] != word.own && (current[i] & ~word.viewBits) != word.changed)
            return;
    }

    const u32 width = nds->GPU.GPU3D.GetViewWidth();
    const u32 height = 192 + 2 * nds->GPU.GPU3D.GetViewMargin();
    const bool isWide = width > 256 || height > 192;
    for (u32 i = 0; i < known->wordCount; i++)
    {
        const Word& word = known->words[i];
        const u32 wanted = isWide ? word.changed | known->getViewBits(i, width, height) : word.own;
        // Through the bus, so that the JIT drops what it compiled from here
        if (current[i] != wanted)
            nds->ARM9Write32(word.address, wanted);
    }
}

}
