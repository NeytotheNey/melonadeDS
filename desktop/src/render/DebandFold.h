// Port of DebandFold.kt: whether deband runs in the screen shader, once per drawn pixel, or in the pre-pass, once per texel; no GL.
#pragma once

namespace Frontend
{

// deband in the screen shader when the filter allows it and the screens draw fewer pixels than texels; a Lua effect's passes still need the top screen's done before
inline bool ShouldFoldDeband(bool isSwitchOn, bool canFilterFold, long long drawnPixels, long long frameTexels)
{
    return isSwitchOn && canFilterFold && drawnPixels >= 1 && drawnPixels < frameTexels;
}

// Whether the bottom screen's draw debands it under a Lua effect: only if that looks as without the effect, and costs less than a pass over [passTexels].
// Android's goes through every surface's draw, and a window here only has its own.
inline bool LeavesBottomDeband(bool foldsDeband, long long bottomDrawnPixels, long long passTexels)
{
    return foldsDeband && bottomDrawnPixels >= 1 && bottomDrawnPixels < passTexels;
}

}
