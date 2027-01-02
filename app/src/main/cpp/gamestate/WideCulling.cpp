#include "WideCulling.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "NDS.h"

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u32;

static constexpr u32 kMaxWords = 17;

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
    // Only there once the game has unpacked its code, which copies from what is already unpacked, so no changed instruction gets copied
    u32 lastUnpackedAddress;
    u32 lastUnpackedWord;
    u32 wordCount;
    Word words[kMaxWords];
    // The view bits of words[index]
    u32 (*getViewBits)(melonDS::NDS& nds, u32 index, u32 width, u32 height);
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
static u32 getMarioKartBits(melonDS::NDS&, u32 index, u32 width, u32 height)
{
    if (index != 2)
        return 0;
    u32 shift = width <= 2 * 256 && height <= 2 * 192 ? 1 : 2;
    return shift << 7;
}

// Near, 0x1000 at 256x192, as the edges are near * tan * the scene's own aspect ratio.
static u32 getMario64Bits(melonDS::NDS&, u32, u32 width, u32 height)
{
    return encodeImmediate(std::max(0x1000 * width / 256, (0x1000 * height + 191) / 192));
}

// Characters in view load their pictures into a pool of limited size, where one in the wings must never take the room of one on the DS's screen.
static bool fitsGoldenSunCharacters(melonDS::NDS& nds)
{
    u32 characterCount = 0;
    for (u32 i = 0; i < 8; i++)
        characterCount += nds.ARM9Read32(0x021ED4C4 + 4 * i) != 0;
    for (u32 i = 0; i < 24; i++)
        characterCount += nds.ARM9Read32(0x021ED578 + 4 * i) != 0;
    // Nearly every picture takes 0x4000; the reserve of 0x8000 is for a bigger one (up to 0xC000), effects and other objects, which use the pool too
    return characterCount * 0x5000 + 0x8000 <= nds.ARM9Read32(0x021E5058);
}

// Half of right (or up) checks a view twice as wide (or high); steeper slopes instead would lose big objects centered behind the camera.
static u32 getGoldenSunBits(melonDS::NDS& nds, u32 index, u32 width, u32 height)
{
    const bool isSideShift = index == 0 || index == 2;
    const bool isForCharacters = index == 2 || index == 3;
    if (index > 3 || (isForCharacters && !fitsGoldenSunCharacters(nds)))
        return 0;
    const u32 native = isSideShift ? 256 : 192;
    const u32 wanted = isSideShift ? width : height;
    u32 shift = 0;
    while ((native << shift) < wanted)
        shift++;
    return shift;
}

static constexpr WideCulling::Game kGames[] = {
    // Mario Kart DS: where the camera passes near and far to the function that builds the planes objects are checked against
    {"AMCE", 0x02004000, 0xE585001C, 4, {
        {0x02077214, 0xE5942070, 0xE284C070, 0}, // ldr r2, [r4, #0x70] -> add ip, r4, #0x70
        {0x02077218, 0xE58D2000, 0xE89C000C, 0}, // str r2, [sp] -> ldm ip, {r2, r3}
        {0x0207721C, 0xE5942074, 0xE1A02042, 0xF80}, // ldr r2, [r4, #0x74] -> asr r2, r2, #shift
        {0x02077220, 0xE58D2004, 0xE88D000C, 0}, // str r2, [sp, #4] -> stm sp, {r2, r3}
    }, getMarioKartBits},
    // Super Mario 64 DS (Rev 1): the function that builds the planes
    {"ASME", 0x02008000, 0xE8BD4070, 1, {
        {0x02015524, 0xE5942050, 0xE3A02000, 0xFFF}, // ldr r2, [r4, #0x50] -> mov r2, #near
    }, getMario64Bits},
    // Golden Sun: Dark Dawn: the function that builds the planes, and its two callers; the word, a pointer, is only set while their overlay is ready
    {"BO5E", 0x02083F70, 0x021E4FC0, 17, {
        {0x021227C0, 0xE3510000, 0xE3A08000, 0xF}, // cmp r1, #0 -> mov r8, #sideShift
        {0x021227C4, 0xDA000002, 0xE3A09000, 0xF}, // ble 0x021227D4 -> mov sb, #topShift
        {0x02124464, 0xE58D60B4, 0xE3A08000, 0xF}, // str r6, [sp, #0xB4] -> mov r8, #sideShift
        {0x02124468, 0xE58D60B0, 0xE3A09000, 0xF}, // str r6, [sp, #0xB0] -> mov sb, #topShift
        {0x02124470, 0xEBFB5854, 0xEBFFFF28, 0}, // bl 0x01FFA5C8 -> bl 0x02124118, which builds the planes again
        {0x0212424C, 0xE041C000, 0xE041C850, 0}, // sub ip, r1, r0 -> sub ip, r1, r0, asr r8
        {0x02124254, 0xE0432002, 0xE0432852, 0}, // sub r2, r3, r2 -> sub r2, r3, r2, asr r8
        {0x02124260, 0xE0410000, 0xE0410850, 0}, // sub r0, r1, r0 -> sub r0, r1, r0, asr r8
        {0x021242AC, 0xE081C000, 0xE081C850, 0}, // add ip, r1, r0 -> add ip, r1, r0, asr r8
        {0x021242B4, 0xE0832002, 0xE0832852, 0}, // add r2, r3, r2 -> add r2, r3, r2, asr r8
        {0x021242C0, 0xE0810000, 0xE0810850, 0}, // add r0, r1, r0 -> add r0, r1, r0, asr r8
        {0x0212430C, 0xE081C000, 0xE081C950, 0}, // add ip, r1, r0 -> add ip, r1, r0, asr sb
        {0x02124318, 0xE0832002, 0xE0832952, 0}, // add r2, r3, r2 -> add r2, r3, r2, asr sb
        {0x02124324, 0xE0810000, 0xE0810950, 0}, // add r0, r1, r0 -> add r0, r1, r0, asr sb
        {0x02124370, 0xE0425000, 0xE0425950, 0}, // sub r5, r2, r0 -> sub r5, r2, r0, asr sb
        {0x02124380, 0xE0420000, 0xE0420950, 0}, // sub r0, r2, r0 -> sub r0, r2, r0, asr sb
        {0x0212438C, 0xE0443003, 0xE0443953, 0}, // sub r3, r4, r3 -> sub r3, r4, r3, asr sb
    }, getGoldenSunBits},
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

    // The games widen their view around its middle, so a view off center needs its farther side on both
    const u32 width = nds->GPU.GPU3D.GetViewWidth() + 2 * std::abs(nds->GPU.GPU3D.GetViewShiftX());
    const u32 height = 192 + 2 * (nds->GPU.GPU3D.GetViewMargin() + std::abs(nds->GPU.GPU3D.GetViewShiftY()));
    const bool isWide = width > 256 || height > 192;
    for (u32 i = 0; i < known->wordCount; i++)
    {
        const Word& word = known->words[i];
        const u32 wanted = isWide ? word.changed | known->getViewBits(*nds, i, width, height) : word.own;
        // Through the bus, so that the JIT drops what it compiled from here
        if (current[i] != wanted)
            nds->ARM9Write32(word.address, wanted);
    }
}

}
