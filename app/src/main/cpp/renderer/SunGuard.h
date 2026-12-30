#ifndef SUNGUARD_H
#define SUNGUARD_H

#include <array>

namespace MelonDSAndroid
{

// Sun guard band in DS pixels: columns and rows drawn and filtered around the shown top screen so the march finds off-screen casters.
struct FrameGuard
{
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;

    bool operator==(const FrameGuard&) const = default;
};

// The sides of the shown top screen the sun's march can leave it through, so the ones that need the guard band
struct SunGuardSides
{
    bool left = true;
    bool right = true;
    bool top = true;
    bool bottom = true;

    bool operator==(const SunGuardSides&) const = default;
};

/** The sides for a shown view that starts [shownShiftX] columns further left and [shownShiftY] rows further up than a centered one. */
SunGuardSides pickSunGuardSides(const std::array<float, 3>& direction, const std::array<float, 16>& projection, const std::array<float, 4>& viewport,
                                int shownWidth, int shownMargin, int shownShiftX = 0, int shownShiftY = 0);

/** Guard per side for a requested [guard] at this scale: up to 4x as asked, above that guard * 4 / scale rounded up to even. */
int sunGuardForScale(int guard, int scale);

// A render view the OpenGL renderer is asked for (GLRenderer::SetViewWidth, SetViewMargin and SetViewShift), with the guard band in it
struct SunGuardView
{
    int width = 256;
    int margin = 0;
    int shiftX = 0;
    int shiftY = 0;
    FrameGuard guard;

    bool operator==(const SunGuardView&) const = default;
};

// What the WideMelon camera needs past the zoom step's view while it looks around: columns and rows more per side, negative for fewer.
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

/** The shown view for [band] around a centered one, never without the native screen or past WideMelon's limits; it has no guard. */
SunGuardView lookView(int centeredWidth, int centeredMargin, const LookBand& band);

/** The render view around the shown view for the wanted guard per side, shrinking the band before the shown view. */
SunGuardView sunGuardView(int shownWidth, int shownMargin, const FrameGuard& wanted, int shownShiftX = 0, int shownShiftY = 0);

SunGuardView sunGuardStep(const SunGuardView& drawn, const SunGuardView& building, const SunGuardView& next);

/** The guard band in a frame the OpenGL renderer drew at this size and shift, or the least that centers the shown screen. */
FrameGuard frameGuardFor(int width, int margin, int shiftX, int shiftY, const FrameGuard* noted);

// A frame's guard band and how far the middle of what it shows is right of and below the native screen's
struct FrameCrop
{
    FrameGuard guard;
    int offsetX = 0;
    int offsetY = 0;

    bool operator==(const FrameCrop&) const = default;
};

/** The crop of a frame of [target]'s size whose polygons were built for [drawn]: what only the target has is empty, so it goes with [drawn]'s guard. */
FrameCrop lookCrop(const SunGuardView& target, const SunGuardView& drawn);

/** The columns and rows both views have, with the guard of [view]. */
SunGuardView viewOverlap(const SunGuardView& view, const SunGuardView& other);

}

#endif //SUNGUARD_H
