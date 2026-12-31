#ifndef BATTLENETWORKROM_H
#define BATTLENETWORKROM_H

#include <array>
#include <cstddef>
#include <cstring>
#include "types.h"

namespace MelonDSAndroid
{

/** Reads of a Battle Network game's ROM that leave the target as it is outside of it. */
struct BattleNetworkRom
{
    // The ROM's pointers are addresses in the GBA's memory
    static constexpr melonDS::u32 ADDRESS = 0x08000000;

    const melonDS::u8* data;
    size_t size;

    bool has(melonDS::u32 offset, size_t length) const { return offset <= size && length <= size - offset; }

    template <typename T>
    void read(melonDS::u32 offset, T& target) const
    {
        if (has(offset, sizeof(T)))
            std::memcpy(&target, data + offset, sizeof(T));
    }

    template <typename T>
    T get(melonDS::u32 offset, T fallback) const
    {
        read(offset, fallback);
        return fallback;
    }

    /** The offset of what the pointer at [offset] is to, past the ROM if it is to other memory. */
    melonDS::u32 follow(melonDS::u32 offset) const { return get<melonDS::u32>(offset, 0) - ADDRESS; }
};

/** A palette of the game as 0xAARRGGBB. */
inline std::array<melonDS::u32, 16> convertPalette(const std::array<melonDS::u16, 16>& colors)
{
    std::array<melonDS::u32, 16> argb;
    for (size_t i = 0; i < colors.size(); i++)
    {
        const melonDS::u32 color = (colors[i] & 0x1F) << 19 | (colors[i] >> 5 & 0x1F) << 11 | (colors[i] >> 10 & 0x1F) << 3;
        argb[i] = 0xFF000000 | color | (color >> 5 & 0x070707);
    }
    return argb;
}

}

#endif //BATTLENETWORKROM_H
