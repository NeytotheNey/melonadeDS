#ifndef KIRBYRING_H
#define KIRBYRING_H

#include <vector>
#include "types.h"

namespace MelonDSAndroid
{

/** The level search of KirbyMap, over plain memory. */
namespace KirbyRing
{
    /** The entries of one layer's ring in VRAM, 64x32 tiles as two 32x32 blocks. */
    inline constexpr int kEntries = 64 * 32;
    /** How far past the screen's edge the filled columns reach for sure, in pixels. */
    inline constexpr int kWingPixels = 112;

    /** What the screen shows: both layers' ring entries (the level, then the background) and their scroll. */
    struct Screen
    {
        const melonDS::u16* ring;
        int scrollX[2], scrollY[2];
    };

    /** The ring entries for the columns outside the screen, and how many pixels each layer goes on past each edge. */
    struct Wings
    {
        std::vector<melonDS::u16> map;
        std::vector<bool> mapSet;
        int left[2], right[2];
    };

    /**
     * Reads the level described at [info] in [ram] ([ramSize] bytes, a power of two) and fills [wings] with the columns the ring has outside
     * the screen. False when there is no level or it isn't what the screen shows.
     */
    bool fill(const melonDS::u8* ram, melonDS::u32 ramSize, melonDS::u32 info, const Screen& screen, Wings& wings);
}

}

#endif //KIRBYRING_H
