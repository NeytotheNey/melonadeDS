#include "WideCulling.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "NDS.h"

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u32;

static constexpr u32 kMaxWords = 66;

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

// What the camera's planes are scaled by, in 1/256: half at twice the size
static u32 getSpiritTracksBits(melonDS::NDS& nds, u32 index, u32 width, u32 height)
{
    // With 3D on both screens the other camera shows what is above or below
    const bool isOnBothScreens = nds.ARM9Read32(0x0204A0F8) == 1;
    switch (index)
    {
        case 44: return encodeImmediate(isOnBothScreens ? 0x100 : 0x100 * 192 / height);
        case 51: return encodeImmediate(0x100 * 256 / width);
        default: return 0;
    }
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
    // Zelda: Spirit Tracks (Rev 1): the camera's planes are wide, and the box that the map's objects are checked against is made again from them, only while the game draws and while it checks a character against the planes. Then both are the game's own again, for its logic. The code for that is in the unused end of the ITCM, and keeps what it has to put back on the stack; the first word below is only set once the camera has run
    {"BKIE", 0x020B2474, 0x00000C00, 66, {
        {0x0205C614, 0xEBFE8409, 0xEBFE8E19, 0}, // bl 0x01FFD640 -> bl 0x01FFFE80
        {0x0205C660, 0xEBFE83F6, 0xEBFE8E06, 0}, // bl 0x01FFD640 -> bl 0x01FFFE80
        {0x020709F0, 0xEB012B88, 0xEBFE3D0A, 0}, // bl 0x020BB818 -> bl 0x01FFFE20
        {0x01FFFE20, 0, 0xE92D41F0, 0}, // push {r4, r5, r6, r7, r8, lr}
        {0x01FFFE24, 0, 0xE1A07000, 0}, // mov r7, r0
        {0x01FFFE28, 0, 0xE1A04001, 0}, // mov r4, r1
        {0x01FFFE2C, 0, 0xE59F20E0, 0}, // ldr r2, [pc, #0xE0]
        {0x01FFFE30, 0, 0xE5922000, 0}, // ldr r2, [r2]
        {0x01FFFE34, 0, 0xE0822104, 0}, // add r2, r2, r4, lsl #2
        {0x01FFFE38, 0, 0xE5922004, 0}, // ldr r2, [r2, #4]
        {0x01FFFE3C, 0, 0xEB00001C, 0}, // bl 0x01FFFEB4
        {0x01FFFE40, 0, 0xE92D500F, 0}, // push {r0, r1, r2, r3, ip, lr}
        {0x01FFFE44, 0, 0xE59F80CC, 0}, // ldr r8, [pc, #0xCC]
        {0x01FFFE48, 0, 0xE0888204, 0}, // add r8, r8, r4, lsl #4
        {0x01FFFE4C, 0, 0xE0888184, 0}, // add r8, r8, r4, lsl #3
        {0x01FFFE50, 0, 0xE898500F, 0}, // ldm r8, {r0, r1, r2, r3, ip, lr}
        {0x01FFFE54, 0, 0xE92D500F, 0}, // push {r0, r1, r2, r3, ip, lr}
        {0x01FFFE58, 0, 0xE1A00004, 0}, // mov r0, r4
        {0x01FFFE5C, 0, 0xEB01FFDB, 0}, // bl 0x0207FDD0
        {0x01FFFE60, 0, 0xE1A00007, 0}, // mov r0, r7
        {0x01FFFE64, 0, 0xE1A01004, 0}, // mov r1, r4
        {0x01FFFE68, 0, 0xEB02EE6A, 0}, // bl 0x020BB818
        {0x01FFFE6C, 0, 0xE8BD500F, 0}, // pop {r0, r1, r2, r3, ip, lr}
        {0x01FFFE70, 0, 0xE888500F, 0}, // stm r8, {r0, r1, r2, r3, ip, lr}
        {0x01FFFE74, 0, 0xE8BD500F, 0}, // pop {r0, r1, r2, r3, ip, lr}
        {0x01FFFE78, 0, 0xEB000020, 0}, // bl 0x01FFFF00
        {0x01FFFE7C, 0, 0xE8BD81F0, 0}, // pop {r4, r5, r6, r7, r8, pc}
        {0x01FFFE80, 0, 0xE92D4070, 0}, // push {r4, r5, r6, lr}
        {0x01FFFE84, 0, 0xE1A04001, 0}, // mov r4, r1
        {0x01FFFE88, 0, 0xE1A02000, 0}, // mov r2, r0
        {0x01FFFE8C, 0, 0xEB000008, 0}, // bl 0x01FFFEB4
        {0x01FFFE90, 0, 0xE92D500F, 0}, // push {r0, r1, r2, r3, ip, lr}
        {0x01FFFE94, 0, 0xE1A00002, 0}, // mov r0, r2
        {0x01FFFE98, 0, 0xE1A01004, 0}, // mov r1, r4
        {0x01FFFE9C, 0, 0xEBFFF5E7, 0}, // bl 0x01FFD640
        {0x01FFFEA0, 0, 0xE1A04000, 0}, // mov r4, r0
        {0x01FFFEA4, 0, 0xE8BD500F, 0}, // pop {r0, r1, r2, r3, ip, lr}
        {0x01FFFEA8, 0, 0xEB000014, 0}, // bl 0x01FFFF00
        {0x01FFFEAC, 0, 0xE1A00004, 0}, // mov r0, r4
        {0x01FFFEB0, 0, 0xE8BD8070, 0}, // pop {r4, r5, r6, pc}
        {0x01FFFEB4, 0, 0xE1D200FA, 0}, // ldrsh r0, [r2, #0xA]
        {0x01FFFEB8, 0, 0xE1D211F6, 0}, // ldrsh r1, [r2, #0x16]
        {0x01FFFEBC, 0, 0xE1D232F0, 0}, // ldrsh r3, [r2, #0x20]
        {0x01FFFEC0, 0, 0xE1D2C2FC, 0}, // ldrsh ip, [r2, #0x2C]
        {0x01FFFEC4, 0, 0xE3A05000, 0xFFF}, // mov r5, #yPart
        {0x01FFFEC8, 0, 0xE0060095, 0}, // mul r6, r5, r0
        {0x01FFFECC, 0, 0xE1A06446, 0}, // asr r6, r6, #8
        {0x01FFFED0, 0, 0xE1C260BA, 0}, // strh r6, [r2, #0xA]
        {0x01FFFED4, 0, 0xE0060195, 0}, // mul r6, r5, r1
        {0x01FFFED8, 0, 0xE1A06446, 0}, // asr r6, r6, #8
        {0x01FFFEDC, 0, 0xE1C261B6, 0}, // strh r6, [r2, #0x16]
        {0x01FFFEE0, 0, 0xE3A05000, 0xFFF}, // mov r5, #xPart
        {0x01FFFEE4, 0, 0xE0060395, 0}, // mul r6, r5, r3
        {0x01FFFEE8, 0, 0xE1A06446, 0}, // asr r6, r6, #8
        {0x01FFFEEC, 0, 0xE1C262B0, 0}, // strh r6, [r2, #0x20]
        {0x01FFFEF0, 0, 0xE0060C95, 0}, // mul r6, r5, ip
        {0x01FFFEF4, 0, 0xE1A06446, 0}, // asr r6, r6, #8
        {0x01FFFEF8, 0, 0xE1C262BC, 0}, // strh r6, [r2, #0x2C]
        {0x01FFFEFC, 0, 0xE12FFF1E, 0}, // bx lr
        {0x01FFFF00, 0, 0xE1C200BA, 0}, // strh r0, [r2, #0xA]
        {0x01FFFF04, 0, 0xE1C211B6, 0}, // strh r1, [r2, #0x16]
        {0x01FFFF08, 0, 0xE1C232B0, 0}, // strh r3, [r2, #0x20]
        {0x01FFFF0C, 0, 0xE1C2C2BC, 0}, // strh ip, [r2, #0x2C]
        {0x01FFFF10, 0, 0xE12FFF1E, 0}, // bx lr
        {0x01FFFF14, 0, 0x027E09BC, 0}, // 0x027E09BC
        {0x01FFFF18, 0, 0x027E0CA8, 0}, // 0x027E0CA8
    }, getSpiritTracksBits},
};

// The ARM9's own fast memory for code (ITCM) isn't on the bus.
static u32 readWord(melonDS::NDS& nds, u32 address)
{
    if (address < nds.ARM9.ITCMSize)
        return *(u32*) &nds.ARM9.ITCM[address & (melonDS::ITCMPhysicalSize - 1)];
    return nds.ARM9Read32(address);
}

// Drops what the JIT compiled from here, which the bus does by itself.
static void writeWord(melonDS::NDS& nds, u32 address, u32 value)
{
    if (address < nds.ARM9.ITCMSize)
    {
        *(u32*) &nds.ARM9.ITCM[address & (melonDS::ITCMPhysicalSize - 1)] = value;
        nds.JIT.CheckAndInvalidate<0, melonDS::ARMJIT_Memory::memregion_ITCM>(address);
    }
    else
        nds.ARM9Write32(address, value);
}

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
        current[i] = readWord(*nds, word.address);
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
        // Code where the game has none stays: the game may be in it, and it puts back what it changed
        if (!isWide && word.own == 0)
            continue;
        const u32 wanted = isWide ? word.changed | known->getViewBits(*nds, i, width, height) : word.own;
        if (current[i] != wanted)
            writeWord(*nds, word.address, wanted);
    }
}

}
