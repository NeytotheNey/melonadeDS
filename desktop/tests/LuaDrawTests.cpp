// The app's blend of a screen's Lua drawings into a 1x picture (blendOverlayScreen), which slot and rewind pictures use
#include <cstdio>
#include <string>
#include <vector>

#include "Test.h"
#include "scripting/LuaDraw.h"

using namespace MelonDSAndroid;
using melonDS::u32;

namespace Tests
{

static std::string Show(u32 value)
{
    char text[16];
    snprintf(text, sizeof(text), "0x%08X", value);
    return text;
}

static constexpr u32 kBackground = 0xFF102030;
// Written after the picture, so a blend past its end shows
static constexpr u32 kGuard = 0x12345678;

// A [width] x [height] picture of kBackground with a guard row after it
static std::vector<u32> MakePicture(int width, int height)
{
    std::vector<u32> picture((size_t)width * (height + 1), kBackground);
    for (int x = 0; x < width; x++)
        picture[(size_t)width * height + x] = kGuard;
    return picture;
}

TEST(LuaDraw, aGbaPictureGetsExactlyTheCoveredPixels)
{
    LuaOverlay overlay;
    // Picture pixels 10 to 29 by 5 to 14, and a rect over the 240x160 picture's bottom right corner
    overlay.fillRect(LuaOverlay::Top, {20, 10, 60, 30}, 0xFF00FF00);
    overlay.fillRect(LuaOverlay::Top, {460, 300, 512, 384}, 0xFFFF0000);
    std::vector<u32> picture = MakePicture(240, 160);

    blendOverlayScreen(overlay, LuaOverlay::Top, picture.data(), 240, 160);

    for (int y = 0; y < 160; y++)
    {
        for (int x = 0; x < 240; x++)
        {
            u32 expected = kBackground;
            if (x >= 10 && x < 30 && y >= 5 && y < 15)
                expected = 0xFF00FF00;
            else if (x >= 230 && y >= 150)
                expected = 0xFFFF0000;
            CHECK_EQ(expected, picture[(size_t)y * 240 + x]);
        }
    }
    for (int x = 0; x < 240; x++)
        CHECK_EQ(kGuard, picture[(size_t)240 * 160 + x]);
}

TEST(LuaDraw, aHalfCoveredPixelIsTheAverageOfItsFourOverlayPixels)
{
    LuaOverlay overlay;
    // Overlay columns 21 to 23: half of picture pixel 10, all of 11
    overlay.fillRect(LuaOverlay::Top, {21, 10, 24, 12}, 0xFFFFFFFF);
    std::vector<u32> picture(240 * 160, 0xFF000000);

    blendOverlayScreen(overlay, LuaOverlay::Top, picture.data(), 240, 160);

    CHECK_EQ(0xFF808080u, picture[5 * 240 + 10]);
    CHECK_EQ(0xFFFFFFFFu, picture[5 * 240 + 11]);
    CHECK_EQ(0xFF000000u, picture[5 * 240 + 12]);
}

TEST(LuaDraw, halfAlphaBlendsOverThePictureAndKeepsItsAlpha)
{
    LuaOverlay overlay;
    u32 halfRed = premultiplyColor(0x80FF0000);
    CHECK_EQ(0x80800000u, halfRed);
    overlay.fillRect(LuaOverlay::Top, {0, 0, 4, 2}, halfRed);
    std::vector<u32> picture(240 * 160, 0xFF0000FF);
    picture[1] = 0x000000FF;

    blendOverlayScreen(overlay, LuaOverlay::Top, picture.data(), 240, 160);

    // Blue: 255 * (255 - 128) / 255, rounded
    CHECK_EQ(0xFF80007Fu, picture[0]);
    CHECK_EQ(0x0080007Fu, picture[1]);
    CHECK_EQ(0xFF0000FFu, picture[2]);
}

TEST(LuaDraw, theBottomScreenBlendsFromItsOwnRows)
{
    LuaOverlay overlay;
    overlay.fillRect(LuaOverlay::Bottom, {0, 0, 4, 2}, 0xFFFFFFFF);
    overlay.fillRect(LuaOverlay::Top, {0, 0, 512, 384}, 0xFFFF0000);
    std::vector<u32> picture = MakePicture(256, 192);

    blendOverlayScreen(overlay, LuaOverlay::Bottom, picture.data(), 256, 192);

    for (int i = 0; i < 256 * 192; i++)
        CHECK_EQ(i < 2 ? 0xFFFFFFFFu : kBackground, picture[i]);
    CHECK_EQ(kGuard, picture[256 * 192]);
}

TEST(LuaDraw, aPictureWithoutDrawingsIsUnchanged)
{
    LuaOverlay overlay;
    std::vector<u32> picture = MakePicture(240, 160);
    std::vector<u32> unchanged = picture;

    blendOverlayScreen(overlay, LuaOverlay::Top, picture.data(), 240, 160);
    CHECK(picture == unchanged);

    overlay.fillRect(LuaOverlay::Top, {0, 0, 100, 100}, 0xFFFFFFFF);
    overlay.clear();
    blendOverlayScreen(overlay, LuaOverlay::Top, picture.data(), 240, 160);
    CHECK(picture == unchanged);
}

}
