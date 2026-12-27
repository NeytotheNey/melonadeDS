#ifndef BATTLENETWORKRING_H
#define BATTLENETWORKRING_H

#include <vector>
#include "types.h"

namespace MelonDSAndroid
{

/** The map search of BattleNetworkMap, over plain memory. */
namespace BattleNetworkRing
{
    /** The entries of one layer's ring in VRAM, 64x32 tiles as two 32x32 blocks. */
    inline constexpr int kEntries = 64 * 32;
    /** How far past the screen's edge the filled columns reach for sure, in pixels. */
    inline constexpr int kWingPixels = 112;

    /**
     * Finds the shown part of the map at [header] in [ram] (which holds the largest map from there on) and fills in the columns the ring
     * has outside the screen. [ring] is both layers' entries as shown, [scrollX] and [scrollY] their scroll. [map] and [mapSet] get
     * 2 * kEntries. False when there is no map or it isn't what the screen shows.
     */
    bool fill(const melonDS::u8* ram, melonDS::u32 header, const melonDS::u16* ring, int scrollX, int scrollY,
              std::vector<melonDS::u16>& map, std::vector<bool>& mapSet);
}

}

#endif //BATTLENETWORKRING_H
