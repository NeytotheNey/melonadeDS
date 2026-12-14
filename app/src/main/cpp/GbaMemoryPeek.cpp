#include "GbaMemoryPeek.h"

namespace MelonDSAndroid
{

// The rcheevos GBA map (consoleinfo.c): IWRAM, then EWRAM, then 64 KiB of save memory
static constexpr unsigned IWRAM_SIZE = 0x8000;
static constexpr unsigned EWRAM_START = 0x8000;
static constexpr unsigned EWRAM_SIZE = 0x40000;
static constexpr unsigned SAVE_START = 0x48000;
static constexpr unsigned MAP_END = 0x58000;

static uint8_t regionByte(const uint8_t* region, size_t size, size_t offset)
{
    return region && offset < size ? region[offset] : 0;
}

// A byte past the map reads 0, so a read that starts inside it never leaves it
static uint8_t peekByte(const GbaMemoryView& view, unsigned address)
{
    if (address < EWRAM_START)
        return regionByte(view.iwram, IWRAM_SIZE, address);
    if (address < SAVE_START)
        return regionByte(view.ewram, EWRAM_SIZE, address - EWRAM_START);
    if (address < MAP_END)
        return regionByte(view.save, view.saveSize, address - SAVE_START);
    return 0;
}

bool peekGbaMemory(const GbaMemoryView& view, unsigned address, unsigned numBytes, unsigned& value)
{
    value = 0;
    if (address >= MAP_END)
        return false;

    for (unsigned i = 0; i < numBytes && i < 4; i++)
        value |= (unsigned) peekByte(view, address + i) << (i * 8);
    return true;
}

}
