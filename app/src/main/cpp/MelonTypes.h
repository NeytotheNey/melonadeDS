#ifndef MELONTYPES_H
#define MELONTYPES_H

#include <cstdint>
#include <vector>
#include "types.h"

// Types MelonInstance shares with the frontends (MelonDS.h on Android), kept apart so the shared native code doesn't need MelonDS.h
namespace MelonDSAndroid
{

typedef struct {
    std::vector<melonDS::u32> code;
} Cheat;

#ifdef MELONADE_DEBUG_TOOLS
/** Debug builds only: capture readback stats summed since the last call (compute renderer only). */
struct CaptureStats {
    int64_t maps = 0;
    int64_t waitNs = 0;
    int64_t spinNs = 0;
    int64_t spanNs = 0;
};
#endif

}

#endif //MELONTYPES_H
