// The app's KirbyRing::fill: the level's columns past the screen's edges, from the level in RAM
#include "Test.h"
#include "gamestate/KirbyRing.h"

#include <cstring>

namespace Tests
{

using namespace MelonDSAndroid;
using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

static constexpr u32 RAM_SIZE = 0x40000;
static constexpr u32 INFO = 0x100, GRID = 0x1000, BLOCKS = 0x8000, BACKGROUND = 0x10000;
static constexpr u16 PALETTE = 0xE000;

// A level of 24x24 pixel blocks over a background, with a ring that holds only what the screen shows and junk in the other columns
struct Level
{
    int width[2], height[2], backgroundColumns;
    std::vector<u8> ram = std::vector<u8>(RAM_SIZE);
    std::vector<u16> ring = std::vector<u16>(2 * KirbyRing::kEntries, 0x7777);
    KirbyRing::Screen screen{};
    KirbyRing::Wings wings;

    void write(u32 address, u16 value) { std::memcpy(&ram[address], &value, 2); }

    Level(int levelWidth, int levelHeight, int backgroundWidth) : width{levelWidth, backgroundWidth}, height{levelHeight, 216}, backgroundColumns(backgroundWidth / 8)
    {
        write(INFO + 0x04, (u16) width[0]);
        write(INFO + 0x06, (u16) height[0]);
        write(INFO + 0x14, (u16) width[1]);
        write(INFO + 0x16, (u16) height[1]);
        const u32 pointers[3][2] = {{0x2C, GRID}, {0x34, BLOCKS}, {0x3C, BACKGROUND}};
        for (const auto& pointer : pointers)
        {
            write(INFO + pointer[0], (u16) pointer[1]);
            write(INFO + pointer[0] + 2, (u16) (0x0200 | (pointer[1] >> 16)));
        }
        for (int row = 0; row < height[0] / 24; row++)
            for (int column = 0; column < width[0] / 24; column++)
                write(GRID + (row * (width[0] / 24) + column) * 2, (u16) (block(column, row) | (column % 5 == 0 ? 0x8000 : 0)));
        for (int i = 0; i < 100 * 9; i++)
            write(BLOCKS + i * 2, (u16) (i + 1));
        for (int row = 0; row < height[1] / 8; row++)
            for (int column = 0; column < width[1] / 8; column++)
                write(BACKGROUND + (row * (width[1] / 8) + column) * 2, tile(1, column, row));
    }

    static int block(int column, int row) { return (column * 7 + row * 13) % 100; }

    u16 tile(int layer, int column, int row) const
    {
        if (layer == 1)
            return (u16) (((column + 2 * backgroundColumns) % backgroundColumns * 7919 + row % 27 * 104729) % 1021);
        return (u16) (block(column / 3, row / 3) * 9 + row % 3 * 3 + column % 3 + 1);
    }

    static int entry(int layer, int column, int row)
    {
        return layer * KirbyRing::kEntries + ((column & 63) >> 5) * 1024 + (row & 31) * 32 + (column & 31);
    }

    bool fill(int x, int y, int backgroundX, int backgroundY)
    {
        ring.assign(ring.size(), 0x7777);
        screen = {nullptr, {x, backgroundX}, {y, backgroundY}};
        for (int layer = 0; layer < 2; layer++)
            for (int row = screen.scrollY[layer] / 8; row <= (screen.scrollY[layer] + 191) / 8; row++)
                for (int column = screen.scrollX[layer] / 8; column <= (screen.scrollX[layer] + 255) / 8; column++)
                    ring[entry(layer, column, row)] = tile(layer, column, row) | PALETTE;
        screen.ring = ring.data();
        return KirbyRing::fill(ram.data(), RAM_SIZE, INFO, screen, wings);
    }

    // Whether every column the wings show is the level's
    bool areWingsRight() const
    {
        for (int layer = 0; layer < 2; layer++)
        {
            int x = screen.scrollX[layer];
            for (int row = screen.scrollY[layer] / 8; row <= (screen.scrollY[layer] + 191) / 8; row++)
                for (int column = (x - wings.left[layer]) >> 3; column <= (x + 255 + wings.right[layer]) >> 3; column++)
                {
                    int at = entry(layer, column, row);
                    if ((wings.mapSet[at] ? wings.map[at] : ring[at]) != (tile(layer, column, row) | PALETTE))
                        return false;
                }
        }
        return true;
    }
};

TEST(KirbyRing, theWingsShowTheLevelWhereverTheScreenIs)
{
    Level level(2400, 216, 672);
    for (int x = 0; x <= 2400 - 256; x += 13)
    {
        CHECK(level.fill(x, 12, x / 8 + 4, 4));
        CHECK(level.areWingsRight());
    }
}

// The forest of Spring Breeze's stage 1: its background is 336 pixels wide and repeats
TEST(KirbyRing, aNarrowBackgroundRepeats)
{
    Level level(888, 216, 336);
    for (int x = 0; x <= 888 - 256; x += 7)
    {
        CHECK(level.fill(x, 12, x / 2 + 2, 4));
        CHECK_EQ(level.wings.left[1], level.wings.left[0]);
        CHECK_EQ(level.wings.right[1], level.wings.right[0]);
        CHECK(level.areWingsRight());
    }
}

TEST(KirbyRing, theWingsEndWithTheLevel)
{
    Level level(2400, 216, 672);
    CHECK(level.fill(4, 12, 100, 4));
    CHECK_EQ(level.wings.left[0], 4);
    CHECK_EQ(level.wings.left[1], 4);
    CHECK_EQ(level.wings.right[0], KirbyRing::kWingPixels);
    CHECK(level.fill(2400 - 256, 12, 100, 4));
    CHECK_EQ(level.wings.right[0], 0);
    CHECK_EQ(level.wings.right[1], 0);

    Level room(264, 240, 672);
    CHECK(room.fill(4, 9, 4, 8));
    CHECK_EQ(room.wings.left[1], 4);
    CHECK_EQ(room.wings.right[1], 4);
}

TEST(KirbyRing, anEighthOfTheTilesMayDiffer)
{
    // 33 columns and 25 rows: 103 of the 825 tiles
    for (int layer = 0; layer < 2; layer++)
    {
        Level level(2400, 216, 672);
        CHECK(level.fill(300, 12, 100, 4));
        auto spoil = [&](int first, int last)
        {
            for (int i = first; i < last; i++)
                level.ring[Level::entry(layer, level.screen.scrollX[layer] / 8 + i % 33, level.screen.scrollY[layer] / 8 + i / 33)] ^= 0x400;
        };
        spoil(1, 104);
        CHECK(KirbyRing::fill(level.ram.data(), RAM_SIZE, INFO, level.screen, level.wings));
        spoil(104, 105);
        CHECK(!KirbyRing::fill(level.ram.data(), RAM_SIZE, INFO, level.screen, level.wings));
    }
}

TEST(KirbyRing, anotherScreenIsNotTheLevel)
{
    Level level(2400, 216, 672);
    CHECK(level.fill(300, 12, 100, 4));
    level.ring.assign(level.ring.size(), 0x1234);
    CHECK(!KirbyRing::fill(level.ram.data(), RAM_SIZE, INFO, level.screen, level.wings));

    Level noLevel(2400, 216, 672);
    noLevel.write(INFO + 0x2E, 0);
    CHECK(!noLevel.fill(300, 12, 100, 4));
    Level pastTheEnd(480, 216, 672);
    CHECK(!pastTheEnd.fill(300, 12, 100, 4));
}

}
