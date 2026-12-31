#include "BattleNetworkCompanion.h"

#include <algorithm>
#include <cstring>

namespace MelonDSAndroid
{

using melonDS::s32;
using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

static constexpr size_t RAM_SIZE = 0x40000;
// The backgrounds' 64 KB of video memory
static constexpr size_t BACKGROUND_VRAM = 0x10000 / sizeof(u16);
// A folder slot's chip ID and code
static constexpr int SLOT_SIZE = 2;
static constexpr u8 NO_CHIP = 0xFF;

const BattleNetworkCompanion::Game BattleNetworkCompanion::GAMES[] = {
    // Mega Man Battle Network (USA)
    { 0x1D347971, 0x284, 0x22C, 0x66D0, 0x1C0, 0x4910, { 0x7D70, 0x638614, 0x69D57C, 0x69E310 } },
};

std::unique_ptr<GbaCompanion> BattleNetworkCompanion::create(u32 romCrc32, const u8* rom, size_t romSize)
{
    const Game* game = std::find_if(std::begin(GAMES), std::end(GAMES), [romCrc32](const Game& known) { return known.romCrc32 == romCrc32; });
    return std::unique_ptr<GbaCompanion>(game != std::end(GAMES) ? new BattleNetworkCompanion(*game, rom, romSize) : nullptr);
}

BattleNetworkCompanion::BattleNetworkCompanion(const Game& game, const u8* rom, size_t romSize)
    : GbaCompanion(VALUE_COUNT), game(game), chips(game.chips, rom, romSize), vram(BACKGROUND_VRAM), ram(RAM_SIZE)
{
}

void BattleNetworkCompanion::read(const GbaVideoMemory& memory)
{
    const BattleNetworkWide wide(game.romCrc32, memory);
    const GameState::Scene scene = wide.getScene();
    readStats(scene, memory.ram);
    // Fades, battles and menus keep the last map
    if (scene != GameState::Field && scene != GameState::Text)
    {
        isCopyOld = true;
        return;
    }

    if (isCopyOld || !isCopyOf(wide, memory))
        copyMap(wide, memory);
    values[PLACE_X] = wide.getPlaceX();
    values[PLACE_Y] = wide.getPlaceY();
}

static u32 readUsedSlots(const u8* shuffledFolder)
{
    u32 slotsLeft = 0;
    for (int i = 0; i < BattleNetworkCompanion::FOLDER_CHIPS; i++)
    {
        const u8 slot = shuffledFolder[i];
        if (slot == NO_CHIP)
            continue;
        // Not a shuffled folder
        if (slot >= BattleNetworkCompanion::FOLDER_CHIPS || (slotsLeft >> slot & 1))
            return 0;
        slotsLeft |= 1u << slot;
    }
    return ~slotsLeft & ((1u << BattleNetworkCompanion::FOLDER_CHIPS) - 1);
}

void BattleNetworkCompanion::readStats(GameState::Scene scene, const u8* ram)
{
    // Other scenes can be a part of either, or the title screen
    if (scene != GameState::Field && scene != GameState::Text && scene != GameState::Battle)
        return;

    const bool isInBattle = scene == GameState::Battle;
    u16 hp[2];
    std::memcpy(hp, ram + (isInBattle ? game.battleHp : game.lastingHp), sizeof(hp));
    values[HP] = hp[0];
    values[MAX_HP] = hp[1];
    std::memcpy(&values[ZENNY], ram + game.zenny, sizeof(s32));
    for (int i = 0; i < FOLDER_CHIPS; i++)
    {
        const u8* slot = ram + game.folder + i * SLOT_SIZE;
        values[FOLDER + i] = slot[0] | slot[1] << 8;
    }
    // The last battle's list stays until the next one is shuffled, which the game does in the fade before the battle shows
    values[IS_IN_BATTLE] = isInBattle;
    values[USED_SLOTS] = isInBattle ? (s32) readUsedSlots(ram + game.shuffledFolder) : 0;
}

bool BattleNetworkCompanion::isCopyOf(const BattleNetworkWide& wide, const GbaVideoMemory& memory) const
{
    const u32 address = wide.getMapAddress();
    return wide.isFloorShown() == hasFloor && std::memcmp(ram.data() + address, memory.ram + address, wide.getMapSize()) == 0;
}

void BattleNetworkCompanion::copyMap(const BattleNetworkWide& wide, const GbaVideoMemory& memory)
{
    std::copy_n(memory.io, io.size(), io.begin());
    std::copy_n(memory.palette, palette.size(), palette.begin());
    std::copy_n(memory.oam, oam.size(), oam.begin());
    std::copy_n(memory.vram, vram.size(), vram.begin());
    // BattleNetworkWide made sure that it ends within the RAM
    std::copy_n(memory.ram + wide.getMapAddress(), wide.getMapSize(), ram.begin() + wide.getMapAddress());
    hasFloor = wide.isFloorShown();
    isCopyOld = false;
    values[MAP_ID]++;
    values[MAP_WIDTH] = wide.getMapWidth();
    values[MAP_HEIGHT] = wide.getMapHeight();
}

bool BattleNetworkCompanion::drawPicture(int kind, int pictureId, u32* pixels, size_t size) const
{
    switch (kind)
    {
    case MAP: return drawMap(pictureId, pixels, size);
    case CHIP_ICON: return chips.drawIcon(pictureId, pixels, size);
    case CHIP_PICTURE: return chips.drawPicture(pictureId, pixels, size);
    default: return false;
    }
}

bool BattleNetworkCompanion::drawMap(int mapId, u32* pixels, size_t size) const
{
    std::lock_guard guard(lock);
    if (mapId == 0 || mapId != values[MAP_ID] || size != (size_t) values[MAP_WIDTH] * values[MAP_HEIGHT])
        return false;

    BattleNetworkWide(game.romCrc32, getCopy()).drawMap(pixels);
    // From mGBA's red in the low byte to blue there
    std::transform(pixels, pixels + size, pixels, [](u32 pixel) { return 0xFF000000 | (pixel & 0xFF) << 16 | (pixel & 0xFF00) | (pixel >> 16 & 0xFF); });
    return true;
}

std::optional<std::string> BattleNetworkCompanion::getText(int kind, int textId) const
{
    const BattleNetworkChips::Chip* chip = chips.getChip(textId);
    if (!chip)
        return std::nullopt;
    switch (kind)
    {
    case CHIP_NAME: return chip->name;
    case CHIP_DESCRIPTION: return chip->description;
    // Empty for a chip without any
    case CHIP_DAMAGE: return chip->damage ? std::to_string(chip->damage) : "";
    default: return std::nullopt;
    }
}

}
