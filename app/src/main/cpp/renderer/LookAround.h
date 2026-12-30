#ifndef LOOKAROUND_H
#define LOOKAROUND_H

#include "SunGuard.h"

namespace MelonDSAndroid
{

// What the WideMelon camera needs past the zoom step's view while it looks around: columns and rows more per side, negative for fewer,
// and none of an axis' two while it doesn't look along it.
struct LookBand
{
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;

    bool operator==(const LookBand&) const = default;
};

// How far past each side of the native screen the camera can look: PokeDaisy's margins, less where the game's wings end before them
struct LookLimits
{
    int left = 248;
    int right = 248;
    int rows = 96;
};

// Works out the shown view for the camera's band. While the player looks, each axis keeps one size with room for every pan of the zoom
// step and only moves, as a new size makes the renderer's targets again. Not thread-safe.
class LookView
{
public:
    /** The next frame's view around a centered one: that one itself without a band, never without the native screen or past WideMelon's limits; it has no guard. [isOneSize] gives both axes their room with the first band, for a renderer whose sizes cost more. */
    SunGuardView update(int centeredWidth, int centeredMargin, const LookBand& band, const LookLimits& limits, bool isOneSize);

    /** The biggest view update() gives for a camera's bands around this one. */
    static SunGuardView biggest(int centeredWidth, int centeredMargin);

private:
    // One axis of the view: the columns (or rows) it has past the native screen's two sides, the low one left (or on top)
    struct Axis
    {
        // Both sides together, 0 while not looking
        int size = 0;
        int low = 0;
        int centeredSide = 0;
        int lastNeedLow = 0;
        int lastNeedHigh = 0;

        void update(bool isLooking, int side, int bandLow, int bandHigh, int limitLow, int limitHigh, int maxSide);
    };
    static int sizeFor(int side, int limit, int maxSide);

    Axis x;
    Axis y;
};

}

#endif //LOOKAROUND_H
