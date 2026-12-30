#ifndef WIDECULLING_H
#define WIDECULLING_H

#include <atomic>
#include "types.h"

namespace melonDS { class NDS; }

namespace MelonDSAndroid
{

/** Games that skip objects outside their own 256x192 (Mario Kart DS and Super Mario 64 DS, USA): makes that check fit the wide view. */
class WideCulling
{
public:
    struct Game;

    /** The cart just loaded ([rom] null for none); before the emulator thread runs. */
    void setCart(const melonDS::u8* rom, melonDS::u32 romLength);
    /** Before each frame: makes the game's check fit the view the 3D is built for, and puts its own code back at 256x192; emulator thread. */
    void apply(melonDS::NDS* nds) const;

private:
    // The cart's entry in the table of games, or null
    std::atomic<const Game*> game = nullptr;
};

}

#endif //WIDECULLING_H
