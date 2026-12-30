#ifndef BATTLENETWORKMAP_H
#define BATTLENETWORKMAP_H

#include <atomic>
#include <optional>
#include <vector>
#include "types.h"
#include "renderer/LookAround.h"

namespace melonDS { class NDS; }

namespace MelonDSAndroid
{

/** MegaMan Battle Network 5 DS (USA) in the wide view's wings: its 2D overworld, from the whole map the game keeps in main RAM, and the backdrop of its battles. */
class BattleNetworkMap
{
public:
    /** The cart just loaded ([rom] null for none); before the emulator thread runs. */
    void setCart(const melonDS::u8* rom, melonDS::u32 romLength);
    /** Whether the cart is the game; any thread. */
    bool isKnownCart() const { return isKnown.load(std::memory_order_relaxed); }
    /** Before each frame, after GameState::applyWideBattle: the wings of this frame, or none when the screen isn't the map; emulator thread. Returns how far they go. */
    std::optional<LookLimits> apply(melonDS::NDS* nds);

private:
    // Finds the camera on the map from the scroll and what is on the screen, and fills [map] and [mapSet]; false if it isn't the map.
    bool readMap(melonDS::NDS* nds);
    static bool isBattle(const melonDS::NDS* nds);

    std::atomic_bool isKnown = false;
    // Emulator thread only: the entries for BG1's and BG2's maps in VRAM, and which of them are ours
    std::vector<melonDS::u16> map;
    std::vector<bool> mapSet;
};

}

#endif //BATTLENETWORKMAP_H
