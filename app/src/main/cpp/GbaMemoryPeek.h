#ifndef GBAMEMORYPEEK_H
#define GBAMEMORYPEEK_H

#include <cstddef>
#include <cstdint>

namespace MelonDSAndroid
{

/** The GBA memory RetroAchievements reads; a null region reads as zeros. */
struct GbaMemoryView
{
    // 32 KiB
    const uint8_t* iwram = nullptr;
    // 256 KiB
    const uint8_t* ewram = nullptr;
    // The save memory from offset 0, as mGBA's libretro core maps it; null until the game has a save type
    const uint8_t* save = nullptr;
    size_t saveSize = 0;
};

/** Reads [numBytes] at an rcheevos GBA [address] (consoleinfo.c) byte by byte, little endian; false from 0x58000 up. */
bool peekGbaMemory(const GbaMemoryView& view, unsigned address, unsigned numBytes, unsigned& value);

}

#endif //GBAMEMORYPEEK_H
