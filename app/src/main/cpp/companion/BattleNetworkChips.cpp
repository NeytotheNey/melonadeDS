#include "BattleNetworkChips.h"

#include <algorithm>
#include <cstring>

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

// The table's pointers are addresses in the GBA's memory
static constexpr u32 ROM_ADDRESS = 0x08000000;
// In an entry of the table
static constexpr u32 CHIP_KIND = 11;
static constexpr u32 CHIP_DAMAGE = 12;
static constexpr u32 CHIP_POINTERS_SIZE = 3 * sizeof(u32);
// The game shows ???? for more
static constexpr int MAX_DAMAGE = 9999;

static constexpr int IDS_PER_TEXT_TABLE = 256;
// The longest description has less than 50 bytes
static constexpr u32 MAX_TEXT_BYTES = 64;
static constexpr u8 TEXT_SYMBOL = 0xE5;
static constexpr u8 TEXT_END = 0xE7;
static constexpr u8 TEXT_NEW_LINE = 0xE8;
// Of the text box, with two bytes and with one after them
static constexpr u8 TEXT_PORTRAIT = 0xEC;
static constexpr u8 TEXT_SPEED = 0xF1;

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

// The text of a character, empty for one that no chip's text has
static std::string decode(const BattleNetworkChips::Alphabet& alphabet, u16 code)
{
    if (code == 0)
        return " ";
    if (code <= 10)
        return std::string(1, (char) ('0' + code - 1));
    if (code >= alphabet.firstCapital && code < alphabet.firstCapital + 26)
        return std::string(1, (char) ('A' + code - alphabet.firstCapital));
    if (code >= alphabet.firstSmall && code < alphabet.firstSmall + 26)
        return std::string(1, (char) ('a' + code - alphabet.firstSmall));
    if (code == TEXT_NEW_LINE)
        return "\n";
    const auto symbol = std::find_if(alphabet.symbols.begin(), alphabet.symbols.end(), [code](const auto& known) { return known.code == code; });
    return symbol != alphabet.symbols.end() ? symbol->text : "";
}

static std::string readText(const Rom& rom, const BattleNetworkChips::Alphabet& alphabet, const std::array<u32, 2>& tables, int id)
{
    const u32 table = tables[id / IDS_PER_TEXT_TABLE];
    const u32 start = table + rom.get<u16>(table + id % IDS_PER_TEXT_TABLE * sizeof(u16), 0);
    std::string text;
    for (u32 i = 0; i < MAX_TEXT_BYTES; i++)
    {
        const u8 code = rom.get<u8>(start + i, TEXT_END);
        if (code == TEXT_END)
            break;
        if (code == TEXT_PORTRAIT)
            i += 2;
        else if (code == TEXT_SPEED)
            i++;
        else if (code == TEXT_SYMBOL)
            text += decode(alphabet, (u16) (TEXT_SYMBOL << 8 | rom.get<u8>(start + ++i, TEXT_END)));
        else
            text += decode(alphabet, code);
    }
    return text;
}

static std::string readDamage(const Rom& rom, const BattleNetworkChips::Format& format, u32 entry)
{
    const int damage = rom.get<u16>(entry + CHIP_DAMAGE, 0);
    const bool isAttack = format.attackKinds == 0 || (rom.get<u8>(entry + CHIP_KIND, 0) & format.attackKinds) != 0;
    if (damage == 0 || !isAttack)
        return "";
    return damage <= MAX_DAMAGE ? std::to_string(damage) : "????";
}

BattleNetworkChips::BattleNetworkChips(const Format& format, const u8* rom, size_t size) : chips(format.count)
{
    const Rom source = { rom, size };
    source.read(format.iconColors, iconColors);
    for (int id = 0; id < format.count; id++)
    {
        const u32 entry = format.table + id * format.entrySize;
        const u32 pointers = entry + format.entrySize - CHIP_POINTERS_SIZE;
        Chip& chip = chips[id];
        chip.name = readText(source, format.alphabet, format.names, id);
        chip.description = readText(source, format.alphabet, format.descriptions, id);
        chip.damage = readDamage(source, format, entry);
        source.read(source.follow(pointers), chip.icon);
        source.read(source.follow(pointers + sizeof(u32)), chip.picture);
        source.read(source.follow(pointers + 2 * sizeof(u32)), chip.pictureColors);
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
