#ifndef MELONINSTANCEINTERNAL_H
#define MELONINSTANCEINTERNAL_H

#include "types.h"

using namespace melonDS;

namespace MelonDSAndroid
{

const int REWIND_BUFFER_SIZE = 1024 * 1024 * 20; // Use 20MB per savestate
const int REWIND_SCREENSHOT_WIDTH = 256;
const int REWIND_SCREENSHOT_HEIGHT = 384;
const int REWIND_SCREENSHOT_SIZE = REWIND_SCREENSHOT_WIDTH * REWIND_SCREENSHOT_HEIGHT * 4;

// The player's touch in one word (MelonInstance::userTouch): a down flag, x and y
struct PackedTouch
{
    static constexpr u32 DOWN = 1u << 31;

    bool isDown;
    u16 x;
    u16 y;

    static u32 pack(u16 x, u16 y) { return DOWN | ((u32) (x & 0x7FFF) << 16) | y; }
    static PackedTouch unpack(u32 word) { return { (word & DOWN) != 0, (u16) ((word >> 16) & 0x7FFF), (u16) (word & 0xFFFF) }; }
};

}

#endif
