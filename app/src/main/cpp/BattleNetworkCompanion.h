#ifndef BATTLENETWORKCOMPANION_H
#define BATTLENETWORKCOMPANION_H

#include <array>
#include <atomic>
#include <mutex>
#include <vector>
#include "BattleNetworkWide.h"
#include "types.h"

namespace MelonDSAndroid
{

/** What the companion screen of the first Mega Man Battle Network shows: the map, the place on it, HP and zenny. It only reads the game's memory. */
class BattleNetworkCompanion
{
public:
    struct Status
    {
        // Goes up with each new map to draw, 0 before the first
        int mapId = 0;
        // In pixels, as the place of the screen's top left corner on the map
        int mapWidth = 0;
        int mapHeight = 0;
        int placeX = 0;
        int placeY = 0;
        // 0 while HP and zenny are not known
        int maxHp = 0;
        int hp = 0;
        melonDS::u32 zenny = 0;
    };

    /** Whether there is a companion for the ROM with this CRC32. */
    static bool isKnown(melonDS::u32 romCrc32);

    explicit BattleNetworkCompanion(melonDS::u32 romCrc32);

    /** Emulator thread, after a frame: reads the game's [memory] if ask() was called since the last time; never waits. */
    void update(const GbaVideoMemory& memory);
    /** The newest status, and the emulator thread reads the next one; any thread but the emulator's. */
    Status ask();
    /** Draws the map [mapId] as 0xAARRGGBB, which takes a while; false if there is a newer one or [size] is not its number of pixels; any thread but the emulator's. */
    bool drawMap(int mapId, melonDS::u32* pixels, size_t size) const;

private:
    // The registers, the palette and the sprites are 1 KB each
    static constexpr size_t SMALL_REGION = 0x400 / sizeof(melonDS::u16);

    void readStats(GameState::Scene scene, const melonDS::u8* ram);
    bool isCopyOf(const BattleNetworkWide& wide, const GbaVideoMemory& memory) const;
    void copyMap(const BattleNetworkWide& wide, const GbaVideoMemory& memory);
    GbaVideoMemory getCopy() const { return { io.data(), palette.data(), vram.data(), oam.data(), ram.data() }; }

    const melonDS::u32 romCrc32;
    // Set by the thread that asks, cleared by the emulator thread
    std::atomic_bool isAsked = false;

    // Guards all below; the emulator thread only tries it, so a drawing never holds up a frame
    mutable std::mutex lock;
    Status status;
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
