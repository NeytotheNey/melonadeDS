#ifndef KIRBYMAP_H
#define KIRBYMAP_H

#include <atomic>
#include <optional>
#include "types.h"
#include "renderer/LookAround.h"
#include "KirbyRing.h"

namespace melonDS { class NDS; }

namespace MelonDSAndroid
{

/** Kirby Super Star Ultra (USA) in the wide view's wings: its 2D levels, from the level the game keeps in main RAM. */
class KirbyMap
{
public:
    /** The cart just loaded ([rom] null for none); before the emulator thread runs. */
    void setCart(const melonDS::u8* rom, melonDS::u32 romLength);
    /** Whether the cart is the game; any thread. */
    bool isKnownCart() const { return isKnown.load(std::memory_order_relaxed); }
    /** Before each frame, after GameState::applyWideBattle: the wings of this frame, or none when the screen isn't a level; emulator thread. Returns how far they go. */
    std::optional<LookLimits> apply(melonDS::NDS* nds);

private:
    std::atomic_bool isKnown = false;
    // Emulator thread only
    KirbyRing::Wings wings;
};

}

#endif //KIRBYMAP_H
