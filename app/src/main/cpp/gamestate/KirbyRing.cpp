#include "KirbyRing.h"

#include <algorithm>
#include <cstring>

namespace MelonDSAndroid::KirbyRing
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

// The level's description: sizes in pixels (u16 width, u16 height) and pointers
static constexpr u32 kLevelSize = 0x04;
static constexpr u32 kBackgroundSize = 0x14;
static constexpr u32 kGridPointer = 0x2C;
static constexpr u32 kBlocksPointer = 0x34;
static constexpr u32 kBackgroundPointer = 0x3C;
// The level is a grid of blocks, 3x3 tiles each; a block's number has a flag in its top bit
static constexpr int kBlockTiles = 3;
static constexpr u16 kBlockMask = 0x7FFF;
// The entries in RAM have no palette; the ring's all have the same
static constexpr u16 kPaletteMask = 0xF000;
// The screen covers 32 or 33 of the ring's 64 columns; 15 of the others are for the left wing, the rest for the right one
static constexpr int kLeftColumns = 15;

static int ringEntry(int layer, int column, int row)
{
    int x = column & 63, y = row & 31;
    return layer * kEntries + (x >> 5) * 1024 + y * 32 + (x & 31);
}

bool fill(const u8* ram, u32 ramSize, u32 info, const Screen& screen, Wings& wings)
{
    auto read16 = [&](u32 address) -> u16
    {
        u16 value;
        std::memcpy(&value, &ram[address & (ramSize - 2)], sizeof(value));
        return value;
    };
    // An address in main RAM, or 0
    auto readPointer = [&](u32 address) -> u32
    {
        u32 value = read16(address) | ((u32) read16(address + 2) << 16);
        return (value >> 24) == 0x02 && (value & 1) == 0 ? value : 0;
    };

    const u32 grid = readPointer(info + kGridPointer), blocks = readPointer(info + kBlocksPointer), background = readPointer(info + kBackgroundPointer);
    const int width[2] = {read16(info + kLevelSize), read16(info + kBackgroundSize)};
    const int height[2] = {read16(info + kLevelSize + 2), read16(info + kBackgroundSize + 2)};
    if (!grid || !blocks || !background)
        return false;
    // The background may be smaller than what shows of it, as it repeats
    if (screen.scrollX[0] + 256 > width[0] || screen.scrollY[0] + 192 > height[0] || width[1] < 8 || height[1] < 8)
        return false;

    auto repeat = [](int position, int size) { return (position % size + size) % size; };
    auto mapEntry = [&](int layer, int column, int row) -> u16
    {
        if (layer == 1)
            return read16(background + (repeat(row, height[1] / 8) * (width[1] / 8) + repeat(column, width[1] / 8)) * 2);
        u16 block = read16(grid + (row / kBlockTiles * (width[0] / (8 * kBlockTiles)) + column / kBlockTiles) * 2) & kBlockMask;
        return read16(blocks + (block * kBlockTiles * kBlockTiles + row % kBlockTiles * kBlockTiles + column % kBlockTiles) * 2);
    };

    wings.map.assign(2 * kEntries, 0);
    wings.mapSet.assign(2 * kEntries, false);
    const int left = std::min(screen.scrollX[0], kWingPixels), right = std::min(width[0] - 256 - screen.scrollX[0], kWingPixels);
    for (int layer = 0; layer < 2; layer++)
    {
        const int firstColumn = screen.scrollX[layer] >> 3, firstRow = screen.scrollY[layer] >> 3;
        const int columns = (((screen.scrollX[layer] & 7) + 255) >> 3) + 1, rows = (((screen.scrollY[layer] & 7) + 191) >> 3) + 1;
        const u16 palette = screen.ring[ringEntry(layer, firstColumn, firstRow)] & kPaletteMask;
        // An eighth of the tiles may differ; one more is a screen that isn't the level, or a level that's still being set up
        int misses = 0;
        for (int row = firstRow; row < firstRow + rows; row++)
        {
            for (int column = firstColumn; column < firstColumn + columns; column++)
                misses += screen.ring[ringEntry(layer, column, row)] != (mapEntry(layer, column, row) | palette);
        }
        if (misses > rows * columns / 8)
            return false;

        for (int row = firstRow; row < firstRow + rows; row++)
        {
            for (int column = firstColumn - kLeftColumns; column < firstColumn + 64 - kLeftColumns; column++)
            {
                if ((column >= firstColumn && column < firstColumn + columns) || (layer == 0 && (column < 0 || column >= width[0] / 8)))
                    continue;
                int entry = ringEntry(layer, column, row);
                wings.map[entry] = mapEntry(layer, column, row) | palette;
                wings.mapSet[entry] = true;
            }
        }
        wings.left[layer] = left;
        wings.right[layer] = right;
    }
    return true;
}

}
