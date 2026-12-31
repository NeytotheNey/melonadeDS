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
// Where the game sees them
static constexpr u32 RAM_ADDRESS = 0x02000000;
static constexpr u32 ROM_ADDRESS = 0x08000000;
static constexpr u8 NO_CHIP = 0xFF;
static constexpr int CODE_SHIFT = 16;

static constexpr BattleNetworkChips::Alphabet::Symbol FIRST_SYMBOLS[] = {
    { 0x5E, "-" }, { 0xE500, "!" }, { 0xE502, "?" }, { 0xE509, "&" }, { 0xE50A, "'" }, { 0xE512, "<" }, { 0xE514, "," },
    { 0xE516, "." }, { 0xE518, "/" }, { 0xE51D, "[" }, { 0xE51E, "]" }, { 0xE53D, "=" },
};
// The second and third version of a chip have one character for it
static constexpr BattleNetworkChips::Alphabet::Symbol SECOND_SYMBOLS[] = {
    { 0x3F, "V2" }, { 0x40, "V3" }, { 0x41, "-" }, { 0x43, "=" }, { 0x46, "+" }, { 0x4A, "!" },
    { 0x4D, "&" }, { 0x4E, "," }, { 0x50, "." }, { 0x53, "'" }, { 0x56, "/" },
};
static constexpr BattleNetworkChips::Alphabet FIRST_ALPHABET = { 95, 121, FIRST_SYMBOLS };
static constexpr BattleNetworkChips::Alphabet SECOND_ALPHABET = { 37, 11, SECOND_SYMBOLS };

const BattleNetworkCompanion::Game BattleNetworkCompanion::GAMES[] = {
    // Mega Man Battle Network (USA)
    {
        .id = 1, .romCrc32 = 0x1D347971, .zenny = 0x284, .lastingHp = 0x22C, .battleHp = 0x66D0,
        .folders = 0x1C0, .folderCount = 1, .equippedFolder = 0, .slotSize = 2, .battleFolder = 0x240, .shuffledFolder = 0x4910,
        .lessonFolders = 0x7CE4, .lessonFolderCount = 2,
        .chips = { .count = 240, .table = 0x7D70, .entrySize = 28, .attackKinds = 0, .iconColors = 0x638614,
            .names = { 0x69D57C }, .descriptions = { 0x69E310 }, .alphabet = FIRST_ALPHABET },
        .menuArt = std::nullopt,
    },
    // 2 (USA)
    {
        .id = 2, .romCrc32 = 0x6D961F82, .zenny = 0xE34, .lastingHp = 0xDE0, .battleHp = 0x8A94,
        .folders = 0xAB0, .folderCount = 3, .equippedFolder = 0xDC2, .slotSize = 4, .battleFolder = 0xDF0, .shuffledFolder = 0x5EC0,
        .lessonFolders = 0x9ADC, .lessonFolderCount = 3,
        .chips = { .count = 271, .table = 0xE450, .entrySize = 32, .attackKinds = 5, .iconColors = 0x6C0CE8,
            .names = { 0x728570, 0x728FC4 }, .descriptions = { 0x72942C, 0x72B8F4 }, .alphabet = SECOND_ALPHABET },
        .menuArt = BattleNetworkMenuArt::Format { .tiles = 0x6CE840, .mapColumns = 24, .colors = 0x6D2150, .places = { {
            { .map = 0x6CF694, .x = 0, .y = 2, .width = 32, .height = 25, .shownColors = 0x1F88 },
            { .map = 0x6CF710, .x = 2, .y = 2, .width = 6, .height = 8, .shownColors = 0xD880 },
            { .map = 0x6CF73E, .x = 1, .y = 2, .width = 5, .height = 8, .shownColors = 0xD880 },
        } } },
    },
};

std::unique_ptr<GbaCompanion> BattleNetworkCompanion::create(u32 romCrc32, const u8* rom, size_t romSize)
{
    const Game* game = std::find_if(std::begin(GAMES), std::end(GAMES), [romCrc32](const Game& known) { return known.romCrc32 == romCrc32; });
    return std::unique_ptr<GbaCompanion>(game != std::end(GAMES) ? new BattleNetworkCompanion(*game, rom, romSize) : nullptr);
}

BattleNetworkCompanion::BattleNetworkCompanion(const Game& game, const u8* rom, size_t romSize)
    : GbaCompanion(game.id, VALUE_COUNT), game(game), chips(game.chips, rom, romSize),
      menuArt(game.menuArt ? BattleNetworkMenuArt(*game.menuArt, rom, romSize) : BattleNetworkMenuArt()), vram(BACKGROUND_VRAM), ram(RAM_SIZE)
{
    const u32 lessonsSize = game.lessonFolderCount * getFolderSize();
    if (game.lessonFolders + lessonsSize <= romSize)
        lessonFolders.assign(rom + game.lessonFolders, rom + game.lessonFolders + lessonsSize);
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

const u8* BattleNetworkCompanion::findFolder(bool isInBattle, const u8* ram) const
{
    if (!isInBattle)
    {
        const int index = game.folderCount > 1 ? ram[game.equippedFolder] : 0;
        return index < game.folderCount ? ram + game.folders + index * getFolderSize() : nullptr;
    }

    u32 address;
    std::memcpy(&address, ram + game.battleFolder, sizeof(address));
    auto isIn = [&](u32 folders, int count) { return address >= folders && address < folders + count * getFolderSize() && (address - folders) % getFolderSize() == 0; };
    if (isIn(RAM_ADDRESS + game.folders, game.folderCount))
        return ram + (address - RAM_ADDRESS);
    const u32 lessons = ROM_ADDRESS + game.lessonFolders;
    return !lessonFolders.empty() && isIn(lessons, game.lessonFolderCount) ? lessonFolders.data() + (address - lessons) : nullptr;
}

s32 BattleNetworkCompanion::readSlot(const u8* slot) const
{
    int id = 0, code = 0;
    const u32 half = game.slotSize / 2;
    std::memcpy(&id, slot, half);
    std::memcpy(&code, slot + half, half);
    return id != 0 && chips.getChip(id) ? id | code << CODE_SHIFT : 0;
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
    const u8* folder = findFolder(isInBattle, ram);
    for (int i = 0; i < FOLDER_CHIPS; i++)
        values[FOLDER + i] = folder ? readSlot(folder + i * game.slotSize) : 0;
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
    case MENU_ART: return menuArt.draw(pictureId, pixels, size);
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
    case CHIP_DAMAGE: return chip->damage;
    default: return std::nullopt;
    }
}

}
