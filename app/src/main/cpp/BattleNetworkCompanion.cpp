#include "BattleNetworkCompanion.h"

#include <algorithm>
#include <cstring>

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

// Mega Man Battle Network (USA)
static constexpr u32 ROM_CRC32 = 0x1D347971;

static constexpr size_t RAM_SIZE = 0x40000;
// The backgrounds' 64 KB of video memory
static constexpr size_t BACKGROUND_VRAM = 0x10000 / sizeof(u16);

// In main RAM
static constexpr u32 ZENNY = 0x284;
// Two u16 that both held 100 where they were seen: probably the HP outside battles, the order of current and highest is not known
static constexpr u32 LASTING_HP = 0x22C;
// The current HP, then the highest; both 0 before the first battle
static constexpr u32 BATTLE_HP = 0x66D0;

bool BattleNetworkCompanion::isKnown(u32 romCrc32)
{
    return romCrc32 == ROM_CRC32;
}

BattleNetworkCompanion::BattleNetworkCompanion(u32 romCrc32) : romCrc32(romCrc32), vram(BACKGROUND_VRAM), ram(RAM_SIZE)
{
}

void BattleNetworkCompanion::update(const GbaVideoMemory& memory)
{
    if (!isAsked.load(std::memory_order_relaxed)) [[likely]]
        return;
    std::unique_lock guard(lock, std::try_to_lock);
    // The map is being drawn, so a later frame does it
    if (!guard)
        return;

    isAsked.store(false, std::memory_order_relaxed);
    const BattleNetworkWide wide(romCrc32, memory);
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
    status.placeX = wide.getPlaceX();
    status.placeY = wide.getPlaceY();
}

void BattleNetworkCompanion::readStats(GameState::Scene scene, const u8* ram)
{
    // Other scenes can be a part of either, or the title screen
    if (scene != GameState::Field && scene != GameState::Text && scene != GameState::Battle)
        return;

    u16 pair[2];
    std::memcpy(pair, ram + (scene == GameState::Battle ? BATTLE_HP : LASTING_HP), sizeof(pair));
    // Right for the lasting pair in either order
    status.hp = std::min(pair[0], pair[1]);
    status.maxHp = std::max(pair[0], pair[1]);
    std::memcpy(&status.zenny, ram + ZENNY, sizeof(status.zenny));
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
    status.mapId++;
    status.mapWidth = wide.getMapWidth();
    status.mapHeight = wide.getMapHeight();
}

BattleNetworkCompanion::Status BattleNetworkCompanion::ask()
{
    isAsked.store(true, std::memory_order_relaxed);
    std::lock_guard guard(lock);
    return status;
}

bool BattleNetworkCompanion::drawMap(int mapId, u32* pixels, size_t size) const
{
    std::lock_guard guard(lock);
    if (mapId == 0 || mapId != status.mapId || size != (size_t) status.mapWidth * status.mapHeight)
        return false;

    BattleNetworkWide(romCrc32, getCopy()).drawMap(pixels);
    // From mGBA's red in the low byte to blue there
    std::transform(pixels, pixels + size, pixels, [](u32 pixel) { return 0xFF000000 | (pixel & 0xFF) << 16 | (pixel & 0xFF00) | (pixel >> 16 & 0xFF); });
    return true;
}

}
