#ifndef MARIOKARTCULLING_H
#define MARIOKARTCULLING_H

#include <atomic>
#include "types.h"

namespace melonDS { class NDS; }

namespace MelonDSAndroid
{

/** Mario Kart DS (USA) in the wide view: the game skips racers, items and trees outside its own 256x192, so this widens that check. */
class MarioKartCulling
{
public:
    /** The cart just loaded ([rom] null for none); before the emulator thread runs. */
    void setCart(const melonDS::u8* rom, melonDS::u32 romLength);
    /** Before each frame: makes the game's check fit the view the 3D is built for, and puts its own code back at 256x192; emulator thread. */
    void apply(melonDS::NDS* nds) const;

private:
    std::atomic_bool isKnown = false;
};

}

#endif //MARIOKARTCULLING_H
