#include "BattleNetworkRing.h"

#include <cstring>

namespace MelonDSAndroid::BattleNetworkRing
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

// The map: width and height in tiles (u8 each), then the offsets of its two layers (u32 each, from here)
static constexpr u32 kLayersOffset = 0xC;
// Tile 0 is empty
static constexpr u16 kEmptyEntry = 0;
static constexpr u16 kTileMask = 0x3FF;
// The screen covers 32 or 33 of the ring's 64 columns; 15 of the others are for the left wing, the rest for the right one
static constexpr int kLeftColumns = 15;

static int ringEntry(int layer, int column, int row)
{
    int x = column & 63, y = row & 31;
    return layer * kEntries + (x >> 5) * 1024 + y * 32 + (x & 31);
}

bool fill(const u8* ram, u32 header, const u16* ring, int scrollX, int scrollY, std::vector<u16>& map, std::vector<bool>& mapSet)
{
    const int width = ram[header], height = ram[header + 1];
    u32 offsets[2];
    std::memcpy(offsets, &ram[header + 4], sizeof(offsets));
    if (width == 0 || height == 0 || offsets[0] != kLayersOffset || offsets[1] != kLayersOffset + (u32) (width * height * 2))
        return false;

    auto isOnMap = [&](int column, int row) { return column >= 0 && column < width && row >= 0 && row < height; };
    auto mapEntry = [&](int layer, int column, int row) -> u16
    {
        u16 entry;
        std::memcpy(&entry, &ram[header + offsets[layer] + (row * width + column) * 2], sizeof(entry));
        return entry;
    };

    // The scroll is the screen's middle from the map's middle, but only sure within the ring (512x256): of the places on the map that
    // far apart, the one whose tiles are on the screen is right
    scrollX &= 0x1FF;
    scrollY &= 0xFF;
    const int ringColumn = scrollX >> 3, ringRow = scrollY >> 3;
    const int columns = (((scrollX & 7) + 255) >> 3) + 1, rows = (((scrollY & 7) + 191) >> 3) + 1;
    // An eighth of the tiles may differ; one more is a screen that isn't the map, or a map that's still being set up
    int bestMisses = 2 * rows * columns / 8 + 1, bestColumn = 0, bestRow = 0;
    bool isFound = false;
    // The misses at a place, or [bestMisses] and up once it can't be the best
    auto countMisses = [&](int mapColumn, int mapRow)
    {
        int misses = 0;
        for (int row = 0; row < rows && misses < bestMisses; row++)
        {
            for (int layer = 0; layer < 2; layer++)
            {
                for (int column = 0; column < columns; column++)
                {
                    u16 shown = ring[ringEntry(layer, ringColumn + column, ringRow + row)];
                    misses += isOnMap(mapColumn + column, mapRow + row) ? shown != mapEntry(layer, mapColumn + column, mapRow + row)
                                                                        : (shown & kTileMask) != 0;
                }
            }
        }
        return misses;
    };
    const int firstX = ((scrollX + width * 4 - 128) & 0x1FF) - 512, firstY = ((scrollY + height * 4 - 96) & 0xFF) - 256;
    for (int y = firstY; y < height * 8 && bestMisses > 0; y += 256)
    {
        for (int x = firstX; x < width * 8 && bestMisses > 0; x += 512)
        {
            int misses = countMisses(x >> 3, y >> 3);
            if (misses < bestMisses)
            {
                isFound = true;
                bestMisses = misses;
                bestColumn = x >> 3;
                bestRow = y >> 3;
            }
        }
    }
    if (!isFound)
        return false;

    map.assign(2 * kEntries, kEmptyEntry);
    mapSet.assign(2 * kEntries, false);
    for (int layer = 0; layer < 2; layer++)
    {
        for (int row = 0; row < rows; row++)
        {
            for (int column = -kLeftColumns; column < 64 - kLeftColumns; column++)
            {
                if (column >= 0 && column < columns)
                    continue;
                int entry = ringEntry(layer, ringColumn + column, ringRow + row);
                if (isOnMap(bestColumn + column, bestRow + row))
                    map[entry] = mapEntry(layer, bestColumn + column, bestRow + row);
                mapSet[entry] = true;
            }
        }
    }
    return true;
}

}
