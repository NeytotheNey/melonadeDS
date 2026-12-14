// The GBA RetroAchievements memory peek (GbaMemoryPeek): the rcheevos map's edges, the save's size and the byte order
#include <cstdint>
#include <vector>

#include "GbaMemoryPeek.h"
#include "Test.h"

using namespace MelonDSAndroid;

namespace Tests
{

// IWRAM, EWRAM and a save of [saveSize] bytes, each byte its own offset's low byte plus a region mark
struct GbaMemory
{
    std::vector<uint8_t> iwram = std::vector<uint8_t>(0x8000);
    std::vector<uint8_t> ewram = std::vector<uint8_t>(0x40000);
    std::vector<uint8_t> save;

    explicit GbaMemory(size_t saveSize) : save(saveSize)
    {
        for (size_t i = 0; i < iwram.size(); i++)
            iwram[i] = (uint8_t) (0x10 + i);
        for (size_t i = 0; i < ewram.size(); i++)
            ewram[i] = (uint8_t) (0x20 + i);
        for (size_t i = 0; i < save.size(); i++)
            save[i] = (uint8_t) (0x30 + i);
    }

    GbaMemoryView view() const { return { iwram.data(), ewram.data(), save.empty() ? nullptr : save.data(), save.size() }; }
};

// The value read, or UNMAPPED, which no check expects
static constexpr unsigned UNMAPPED = 0xDEADBEEF;
static unsigned Peek(const GbaMemoryView& view, unsigned address, unsigned numBytes)
{
    unsigned value = 0;
    return peekGbaMemory(view, address, numBytes, value) ? value : UNMAPPED;
}

TEST(GbaMemoryPeek, iwramEwramEdge)
{
    GbaMemory memory(0x10000);
    memory.iwram[0x7FFF] = 0xAA;
    memory.ewram[0] = 0xBB;

    CHECK_EQ(0xAA, (int) Peek(memory.view(), 0x7FFF, 1));
    CHECK_EQ(0xBB, (int) Peek(memory.view(), 0x8000, 1));
}

TEST(GbaMemoryPeek, ewramSaveEdge)
{
    GbaMemory memory(0x10000);
    memory.ewram[0x3FFFF] = 0xCC;
    memory.save[0] = 0xDD;

    CHECK_EQ(0xCC, (int) Peek(memory.view(), 0x47FFF, 1));
    CHECK_EQ(0xDD, (int) Peek(memory.view(), 0x48000, 1));
}

TEST(GbaMemoryPeek, readAcrossARegionEdgeTakesEachRegionsBytes)
{
    GbaMemory memory(0x10000);
    memory.iwram[0x7FFE] = 0x01;
    memory.iwram[0x7FFF] = 0x02;
    memory.ewram[0] = 0x03;
    memory.ewram[1] = 0x04;

    CHECK_EQ(0x04030201, (int) Peek(memory.view(), 0x7FFE, 4));
}

TEST(GbaMemoryPeek, eepromSaveReadsZeroPastItsSize)
{
    GbaMemory memory(512);
    memory.save[511] = 0xEE;

    CHECK_EQ(0xEE, (int) Peek(memory.view(), 0x48000 + 511, 1));
    CHECK_EQ(0, (int) Peek(memory.view(), 0x48000 + 512, 1));
    CHECK_EQ(0, (int) Peek(memory.view(), 0x57FFC, 4));
    // The last save byte, then three past it
    CHECK_EQ(0xEE, (int) Peek(memory.view(), 0x48000 + 511, 4));
}

TEST(GbaMemoryPeek, nullSaveReadsZero)
{
    GbaMemory memory(0);
    GbaMemoryView view = memory.view();

    CHECK(view.save == nullptr);
    CHECK_EQ(0, (int) Peek(view, 0x48000, 4));
    CHECK_EQ(0, (int) Peek(view, 0x57FFF, 1));
}

TEST(GbaMemoryPeek, pastTheMapIsUnmapped)
{
    GbaMemory memory(0x10000);
    unsigned value = 0xDEADBEEF;

    CHECK(!peekGbaMemory(memory.view(), 0x58000, 1, value));
    CHECK_EQ(0, (int) value);
    CHECK(!peekGbaMemory(memory.view(), 0xFFFFFFFF, 4, value));
    // The last mapped byte, with the three after it read as 0
    memory.save[0xFFFF] = 0x77;
    CHECK_EQ(0x77, (int) Peek(memory.view(), 0x57FFF, 4));
}

TEST(GbaMemoryPeek, bytesAreLittleEndian)
{
    GbaMemory memory(0x10000);
    memory.ewram[0x100] = 0x78;
    memory.ewram[0x101] = 0x56;
    memory.ewram[0x102] = 0x34;
    memory.ewram[0x103] = 0x12;

    CHECK_EQ(0x12345678, (int) Peek(memory.view(), 0x8100, 4));
    CHECK_EQ(0x5678, (int) Peek(memory.view(), 0x8100, 2));
    CHECK_EQ(0x78, (int) Peek(memory.view(), 0x8100, 1));
}

}
