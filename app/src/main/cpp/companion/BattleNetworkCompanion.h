#ifndef BATTLENETWORKCOMPANION_H
#define BATTLENETWORKCOMPANION_H

#include <array>
#include <optional>
#include "BattleNetworkChips.h"
#include "BattleNetworkEmblem.h"
#include "BattleNetworkWide.h"
#include "GbaCompanion.h"

namespace MelonDSAndroid
{

/** The companion of the first two Mega Man Battle Network games: the map, the place on it, HP, zenny and the chip folder. */
class BattleNetworkCompanion : public GbaCompanion
{
public:
    static constexpr int FOLDER_CHIPS = 30;

    // The values, in the order of BattleNetworkReader.kt
    enum Value
    {
        // Goes up with each new map to draw, 0 before the first
        MAP_ID,
        // In pixels, as the place of the screen's top left corner on the map
        MAP_WIDTH,
        MAP_HEIGHT,
        PLACE_X,
        PLACE_Y,
        HP,
        // 0 while HP, zenny and the folder are not known
        MAX_HP,
        ZENNY,
        // A bit for each folder slot whose chip was sent, or in the second game given up for ADD, in the current battle
        USED_SLOTS,
        // From a battle's first moment until the field shows again, so also in a fade, a menu or a game over after it
        IS_IN_BATTLE,
        // For each slot of the folder in use the chip's ID, or 0 for none, and from bit 16 on its code, 0 for A to 25 for Z and 26 for *
        FOLDER,
        VALUE_COUNT = FOLDER + FOLDER_CHIPS
    };

    // The kinds of pictures and texts, as in BattleNetworkReader.kt; a map has its MAP_ID, a chip the ID that the folder has, the emblem any
    enum Picture { MAP, CHIP_ICON, CHIP_PICTURE, EMBLEM };
    enum Text { CHIP_NAME, CHIP_DESCRIPTION, CHIP_DAMAGE };

    static std::unique_ptr<GbaCompanion> create(melonDS::u32 romCrc32, const melonDS::u8* rom, size_t romSize);

    bool drawPicture(int kind, int pictureId, melonDS::u32* pixels, size_t size) const override;
    std::optional<std::string> getText(int kind, int textId) const override;

protected:
    void read(const GbaVideoMemory& memory) override;

private:
    // The registers, the palette and the sprites are 1 KB each
    static constexpr size_t SMALL_REGION = 0x400 / sizeof(melonDS::u16);

    struct Game
    {
        // As in CompanionGames.kt
        int id;
        melonDS::u32 romCrc32;
        // In main RAM
        melonDS::u32 zenny;
        // The HP outside battles, the current one and then the highest; a battle starts from both, and the second game writes back what is left of the current one
        melonDS::u32 lastingHp;
        // The same two in a battle; both 0 before the first one
        melonDS::u32 battleHp;
        // The player's folders one after the other, of FOLDER_CHIPS slots each
        melonDS::u32 folders;
        int folderCount;
        // Which of them is in use, one byte; not read for a game with only one
        melonDS::u32 equippedFolder;
        // Of a slot: the first half is the chip's ID, the second its code
        melonDS::u32 slotSize;
        // A pointer to the folder of the last battle: one of the player's or, in the lessons of the story, of the ROM's
        melonDS::u32 battleFolder;
        // The folder slots in the order a battle deals them, one byte each and NO_CHIP for each chip that is gone
        melonDS::u32 shuffledFolder;
        // The folders of the lessons, one after the other; an offset in the ROM
        melonDS::u32 lessonFolders;
        int lessonFolderCount;
        BattleNetworkChips::Format chips;
        // Only of a game whose companion has the look of its results menu
        std::optional<BattleNetworkEmblem::Format> emblem;
    };
    static const Game GAMES[];

    BattleNetworkCompanion(const Game& game, const melonDS::u8* rom, size_t romSize);

    melonDS::u32 getFolderSize() const { return FOLDER_CHIPS * game.slotSize; }
    void readStats(GameState::Scene scene, const melonDS::u8* ram);
    // The slots of the folder in use, or null if the game's memory has no such folder
    const melonDS::u8* findFolder(bool isInBattle, const melonDS::u8* ram) const;
    melonDS::s32 readSlot(const melonDS::u8* slot) const;
    bool isCopyOf(const BattleNetworkWide& wide, const GbaVideoMemory& memory) const;
    void copyMap(const BattleNetworkWide& wide, const GbaVideoMemory& memory);
    bool drawEmblem(melonDS::u32* pixels, size_t size) const;
    bool drawMap(int mapId, melonDS::u32* pixels, size_t size) const;
    GbaVideoMemory getCopy() const { return { io.data(), palette.data(), vram.data(), oam.data(), ram.data() }; }

    const Game& game;
    const BattleNetworkChips chips;
    // Copied out of the ROM; empty for a game without one
    const std::vector<melonDS::u32> emblem;
    // Copied out of the ROM; empty if it has none
    std::vector<melonDS::u8> lessonFolders;

    // All below is guarded by the lock, as the values are

    // The screen was not on the map since the last copy, so its colors and tiles can be others
    bool isCopyOld = true;
    bool hasFloor = false;
    // The memory at the moment the map was copied; of the main RAM only the map
    std::array<melonDS::u16, SMALL_REGION> io;
    std::array<melonDS::u16, SMALL_REGION> palette;
    std::array<melonDS::u16, SMALL_REGION> oam;
    std::vector<melonDS::u16> vram;
    std::vector<melonDS::u8> ram;
};

}

#endif //BATTLENETWORKCOMPANION_H
