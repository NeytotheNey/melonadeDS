#include "BattleNetworkChips.h"

#include <cstring>

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

// The table's pointers are addresses in the GBA's memory
static constexpr u32 ROM_ADDRESS = 0x08000000;
// An entry of the table
static constexpr u32 CHIP_SIZE = 28;
static constexpr u32 CHIP_DAMAGE = 12;
static constexpr u32 CHIP_ICON = 16;
static constexpr u32 CHIP_PICTURE = 20;
static constexpr u32 CHIP_PICTURE_COLORS = 24;

// The longest description has less than 50 bytes
static constexpr u32 MAX_TEXT_BYTES = 64;
static constexpr u8 TEXT_SYMBOL = 0xE5;
static constexpr u8 TEXT_END = 0xE7;
static constexpr u8 TEXT_NEW_LINE = 0xE8;

namespace
{

/** Reads that leave the target as it is outside the ROM. */
struct Rom
{
    const u8* data;
    size_t size;

    template <typename T>
    void read(u32 offset, T& target) const
    {
        if (offset <= size && sizeof(T) <= size - offset)
            std::memcpy(&target, data + offset, sizeof(T));
    }

    template <typename T>
    T get(u32 offset, T fallback) const
    {
        read(offset, fallback);
        return fallback;
    }

    /** The offset of what the pointer at [offset] is to, past the ROM if it is to other memory. */
    u32 follow(u32 offset) const { return get<u32>(offset, 0) - ROM_ADDRESS; }
};

}

// 0 for a character that no chip's text has
static char decodeCharacter(u8 code)
{
    if (code == 0)
        return ' ';
    if (code <= 10)
        return (char) ('0' + code - 1);
    if (code >= 95 && code <= 120)
        return (char) ('A' + code - 95);
    if (code >= 121 && code <= 146)
        return (char) ('a' + code - 121);
    if (code == 0x5E)
        return '-';
    return code == TEXT_NEW_LINE ? '\n' : 0;
}

// The byte after a TEXT_SYMBOL
static char decodeSymbol(u8 code)
{
    switch (code)
    {
    case 0x00: return '!';
    case 0x02: return '?';
    case 0x09: return '&';
    case 0x0A: return '\'';
    case 0x12: return '<';
    case 0x14: return ',';
    case 0x16: return '.';
    case 0x18: return '/';
    case 0x1D: return '[';
    case 0x1E: return ']';
    case 0x3D: return '=';
    default: return 0;
    }
}

static std::string readText(const Rom& rom, u32 table, int id)
{
    const u32 start = table + rom.get<u16>(table + id * sizeof(u16), 0);
    std::string text;
    for (u32 i = 0; i < MAX_TEXT_BYTES; i++)
    {
        const u8 code = rom.get<u8>(start + i, TEXT_END);
        if (code == TEXT_END)
            break;
        const char character = code == TEXT_SYMBOL ? decodeSymbol(rom.get<u8>(start + ++i, TEXT_END)) : decodeCharacter(code);
        if (character)
            text += character;
    }
    return text;
}

BattleNetworkChips::BattleNetworkChips(const Addresses& addresses, const u8* rom, size_t size) : chips(CHIPS)
{
    const Rom source = { rom, size };
    source.read(addresses.iconColors, iconColors);
    for (int id = 0; id < CHIPS; id++)
    {
        const u32 entry = addresses.table + id * CHIP_SIZE;
        Chip& chip = chips[id];
        chip.name = readText(source, addresses.names, id);
        chip.description = readText(source, addresses.descriptions, id);
        chip.damage = source.get<u16>(entry + CHIP_DAMAGE, 0);
        source.read(source.follow(entry + CHIP_ICON), chip.icon);
        source.read(source.follow(entry + CHIP_PICTURE), chip.picture);
        source.read(source.follow(entry + CHIP_PICTURE_COLORS), chip.pictureColors);
    }
}

static void drawTiles(const u8* tiles, const std::array<u16, 16>& colors, int width, int height, u32* pixels)
{
    std::array<u32, 16> argb;
    for (size_t i = 0; i < colors.size(); i++)
    {
        const u32 color = (colors[i] & 0x1F) << 19 | (colors[i] >> 5 & 0x1F) << 11 | (colors[i] >> 10 & 0x1F) << 3;
        argb[i] = 0xFF000000 | color | (color >> 5 & 0x070707);
    }
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            const int tile = y / 8 * (width / 8) + x / 8;
            const u8 pair = tiles[tile * 32 + y % 8 * 4 + x % 8 / 2];
            pixels[y * width + x] = argb[x & 1 ? pair >> 4 : pair & 0xF];
        }
    }
}

bool BattleNetworkChips::drawIcon(int id, u32* pixels, size_t size) const
{
    const Chip* chip = getChip(id);
    if (!chip || size != ICON_WIDTH * ICON_HEIGHT)
        return false;
    drawTiles(chip->icon.data(), iconColors, ICON_WIDTH, ICON_HEIGHT, pixels);
    return true;
}

bool BattleNetworkChips::drawPicture(int id, u32* pixels, size_t size) const
{
    const Chip* chip = getChip(id);
    if (!chip || size != PICTURE_WIDTH * PICTURE_HEIGHT)
        return false;
    drawTiles(chip->picture.data(), chip->pictureColors, PICTURE_WIDTH, PICTURE_HEIGHT, pixels);
    return true;
}

}
