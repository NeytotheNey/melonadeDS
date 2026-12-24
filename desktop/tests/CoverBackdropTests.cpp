// The backdrop's blur (ui/CoverBackdrop) against the app's CoverBackdropTest
#include <algorithm>
#include <cstdlib>
#include <functional>
#include <vector>

#include "Test.h"
#include "ui/CoverBackdrop.h"

namespace Tests
{

using namespace Ui;

namespace
{

std::vector<uint8_t> Picture(int width, int height, const std::function<int(int x, int y, int channel)>& value)
{
    std::vector<uint8_t> pixels((size_t)width * height * 4);
    for (int i = 0; i < (int)pixels.size(); i++)
        pixels[i] = (uint8_t)value(i / 4 % width, i / 4 / width, i % 4);
    return pixels;
}

}

TEST(CoverBackdrop, aPlainPictureStaysAsItIsUpToItsEdges)
{
    std::vector<uint8_t> plain = Picture(5, 3, [](int, int, int channel) { return 60 * channel + 15; });
    CHECK(BlurPixels(plain, 5, 3) == plain);
}

TEST(CoverBackdrop, aPictureSmallerThanTheBlurIsNoProblem)
{
    std::vector<uint8_t> pixel = Picture(1, 1, [](int, int, int channel) { return 200 + channel; });
    CHECK(BlurPixels(pixel, 1, 1) == pixel);
}

TEST(CoverBackdrop, aDotSpreadsEvenlyToAllSidesInItsOwnChannel)
{
    std::vector<uint8_t> blurred = BlurPixels(Picture(17, 17, [](int x, int y, int channel) { return x == 8 && y == 8 && channel == 1 ? 255 : 0; }),
        17, 17);
    auto at = [&](int x, int y, int channel = 1) { return (int)blurred[(y * 17 + x) * 4 + channel]; };

    CHECK(at(8, 8) > at(10, 8));
    CHECK_EQ(at(10, 8), at(6, 8));
    CHECK_EQ(at(10, 8), at(8, 6));
    CHECK_EQ(at(10, 8), at(8, 10));
    CHECK_EQ(0, at(8, 8, 0));
    CHECK_EQ(0, at(8, 8, 2));
}

TEST(CoverBackdrop, colorsNeverPassTheirAlpha)
{
    std::vector<uint8_t> blurred = BlurPixels(Picture(16, 4, [](int x, int, int channel) { return x < 8 ? 0 : channel == 0 ? 254 : 255; }), 16, 4);
    for (int pixel = 0; pixel < 16 * 4; pixel++)
        CHECK(blurred[pixel * 4] <= blurred[pixel * 4 + 3]);
}

TEST(CoverBackdrop, theHardestEdgeBendsTooLittleForAPixelGridToShow)
{
    std::vector<uint8_t> blurred = BlurPixels(Picture(64, 1, [](int x, int, int) { return x < 32 ? 0 : 255; }), 64, 1);
    // a stretched picture is straight between two pixels, which is off by an eighth of the bend
    int bend = 0;
    for (int x = 1; x < 63; x++)
        bend = std::max(bend, std::abs(blurred[(x - 1) * 4] - 2 * blurred[x * 4] + blurred[(x + 1) * 4]));
    CHECK(bend / 8.f < 2.f);
}

// The app keeps its bitmap premultiplied; here the color has to come back whole next to clear pixels
TEST(CoverBackdrop, clearPixelsDontDarkenTheColorsNextToThem)
{
    Frontend::ArtPixels picture;
    picture.Width = 16;
    picture.Height = 4;
    picture.Rgba = Picture(16, 4, [](int x, int, int channel) { return x < 8 ? 0 : channel == 3 ? 255 : 200; });
    BlurBackdrop(picture);
    // the clear side, two pixels from the edge
    const uint8_t* pixel = &picture.Rgba[6 * 4];
    CHECK(pixel[3] > 20 && pixel[3] < 128);
    CHECK(std::abs(pixel[0] - 200) <= 6);
    CHECK_EQ(255, (int)picture.Rgba[15 * 4 + 3]);
    CHECK_EQ(200, (int)picture.Rgba[15 * 4]);
}

}
