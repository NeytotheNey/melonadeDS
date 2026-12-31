#ifndef GBAVIDEOMEMORY_H
#define GBAVIDEOMEMORY_H

#include "types.h"

namespace MelonDSAndroid
{

/** What the GBA's video unit draws from, in the GBA's own layout, and its main RAM (256 KB). */
struct GbaVideoMemory
{
    const melonDS::u16* io;
    const melonDS::u16* palette;
    const melonDS::u16* vram;
    const melonDS::u16* oam;
    const melonDS::u8* ram;
};

}

#endif //GBAVIDEOMEMORY_H
