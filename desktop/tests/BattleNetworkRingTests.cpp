// The app's BattleNetworkRing::fill: where on the map the screen is, and the columns past its edges
#include "Test.h"
#include "gamestate/BattleNetworkRing.h"

#include <cstring>

namespace Tests
{

using namespace MelonDSAndroid;
using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

static constexpr u32 HEADER = 0x20;

// A map whose every tile differs from its neighbors, with a ring that holds only what the screen shows and junk in the other columns
struct Scene
{
    int width, height;
    std::vector<u8> ram;
    std::vector<u16> ring = std::vector<u16>(2 * BattleNetworkRing::kEntries, 0x7777);
    std::vector<u16> map;
    std::vector<bool> mapSet;
    int scrollX = 0, scrollY = 0;

    Scene(int width, int height) : width(width), height(height), ram(HEADER + 0xC + 255 * 255 * 4)
    {
        ram[HEADER] = (u8) width;
        ram[HEADER + 1] = (u8) height;
        u32 offsets[2] = {0xC, 0xC + (u32) (width * height * 2)};
        std::memcpy(&ram[HEADER + 4], offsets, sizeof(offsets));
        for (int layer = 0; layer < 2; layer++)
            for (int row = 0; row < height; row++)
                for (int column = 0; column < width; column++)
                {
                    u16 entry = tile(layer, column, row);
                    std::memcpy(&ram[HEADER + offsets[layer] + (row * width + column) * 2], &entry, 2);
                }
    }

    u16 tile(int layer, int column, int row) const
    {
        if (column < 0 || column >= width || row < 0 || row >= height)
            return 0;
        return (u16) (((column * 7919 + row * 104729 + layer * 31) % 1021) + 1);
    }

    static int entry(int layer, int column, int row)
    {
        return layer * BattleNetworkRing::kEntries + ((column & 63) >> 5) * 1024 + (row & 31) * 32 + (column & 31);
    }

    // the screen's top left pixel on the map
    void show(int x, int y)
    {
        scrollX = x + 128 - width * 4;
        scrollY = y + 96 - height * 4;
        for (int layer = 0; layer < 2; layer++)
            for (int row = 0; row <= ((scrollY & 7) + 191) >> 3; row++)
                for (int column = 0; column <= ((scrollX & 7) + 255) >> 3; column++)
                    ring[entry(layer, ((scrollX & 0x1FF) >> 3) + column, ((scrollY & 0xFF) >> 3) + row)] = tile(layer, (x >> 3) + column, (y >> 3) + row);
    }

    bool fill() { return BattleNetworkRing::fill(ram.data(), HEADER, ring.data(), scrollX, scrollY, map, mapSet); }

    // whether every pixel of the wings shows the map's own tile, and no entry on the screen was touched
    bool isRight(int x, int y) const
    {
        for (int layer = 0; layer < 2; layer++)
            for (int py = 0; py < 192; py++)
                for (int px = -BattleNetworkRing::kWingPixels; px < 256 + BattleNetworkRing::kWingPixels; px++)
                {
                    int at = entry(layer, ((scrollX & 0x1FF) + px) >> 3, ((scrollY & 0xFF) + py) >> 3);
                    // a tile at the edge is both on the screen and in the wing, so the ring has it
                    bool isInRing = (((scrollX & 0x1FF) + px) >> 3) >= (scrollX & 0x1FF) >> 3 && (((scrollX & 0x1FF) + px) >> 3) <= ((scrollX & 0x1FF) + 255) >> 3;
                    if (mapSet[at] == isInRing || (!isInRing && map[at] != tile(layer, (x + px) >> 3, (y + py) >> 3)))
                        return false;
                }
        return true;
    }
};

TEST(BattleNetworkRing, theWingsShowTheMapWhereverTheScreenIs)
{
    Scene scene(158, 92);
    for (int y = 0; y <= 92 * 8 - 192; y += 61)
        for (int x = 0; x <= 158 * 8 - 256; x += 37)
        {
            scene.ring.assign(scene.ring.size(), 0x7777);
            scene.show(x, y);
            CHECK(scene.fill());
            CHECK(scene.isRight(x, y));
        }
}

TEST(BattleNetworkRing, aRoomSmallerThanTheWideViewIsEmptyAroundIt)
{
    Scene scene(38, 32);
    scene.show(-20, -12);
    CHECK(scene.fill());
    CHECK(scene.isRight(-20, -12));
}

TEST(BattleNetworkRing, extraHighBitsInTheScrollDontMatter)
{
    // Lan's living room: 522 where 10 was meant
    Scene scene(56, 40);
    scene.show(132, 74);
    CHECK(scene.scrollY == 10);
    scene.scrollY += 512;
    CHECK(scene.fill());
    CHECK(scene.isRight(132, 74));
}

TEST(BattleNetworkRing, aFewChangedTilesAreStillTheMap)
{
    Scene scene(158, 92);
    scene.show(342, 90);
    for (int i = 0; i < 100; i++)
        scene.ring[Scene::entry(0, ((scene.scrollX & 0x1FF) >> 3) + i % 25, ((scene.scrollY & 0xFF) >> 3) + i / 25)] = 0x3FF;
    CHECK(scene.fill());
    CHECK(scene.isRight(342, 90));
}

TEST(BattleNetworkRing, anotherPictureIsNotTheMap)
{
    Scene scene(158, 92);
    scene.show(342, 90);
    scene.ring.assign(scene.ring.size(), 0x7777);
    CHECK(!scene.fill());
}

TEST(BattleNetworkRing, noMapHeaderIsNotTheMap)
{
    Scene scene(158, 92);
    scene.show(342, 90);
    scene.ram[HEADER + 8]++;
    CHECK(!scene.fill());
    scene.ram.assign(scene.ram.size(), 0);
    CHECK(!scene.fill());
}

}
