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

SunGuardSides pickSunGuardSides(const std::array<float, 3>& direction, const std::array<float, 16>& projection, const std::array<float, 4>& viewport,
                                int shownWidth, int shownMargin);

/** Guard per side for a requested [guard] at this scale: up to 4x as asked, above that guard * 4 / scale rounded up to even. */
int sunGuardForScale(int guard, int scale);

// A render view the OpenGL or Vulkan renderer is asked for (SetViewWidth, SetViewMargin and SetViewShift), with the guard band in it
struct SunGuardView
{
    int width = 256;
    int margin = 0;
    int shiftX = 0;
    int shiftY = 0;
    FrameGuard guard;

    bool operator==(const SunGuardView&) const = default;
};

/** The render view around the shown view for the wanted guard per side, shrinking the band before the shown view. */
SunGuardView sunGuardView(int shownWidth, int shownMargin, const FrameGuard& wanted);

SunGuardView sunGuardStep(const SunGuardView& drawn, const SunGuardView& building, const SunGuardView& next);

/** The guard band in a frame the OpenGL or Vulkan renderer drew at this size and shift, or the least that centers the shown screen. */
FrameGuard frameGuardFor(int width, int margin, int shiftX, int shiftY, const FrameGuard* noted);

}

#endif //SUNGUARD_H
