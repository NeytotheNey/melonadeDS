// The app's BattleNetworkWide: Mega Man Battle Network's scene past the 240x160 screen, on a made-up map
#include "Test.h"
#include "BattleNetworkWide.h"

#include <cstring>

namespace Tests
{

using namespace MelonDSAndroid;
using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

static constexpr int VIEW_WIDTH = 284;
static constexpr int SIDE = (VIEW_WIDTH - 240) / 2;
static constexpr int FRAME_PIXEL = 0x123456;

// A map of plain tiles, each of one color, in the room setup: BG1 to BG3 scroll together. Only BG2 has colors; the others are empty but for what a test puts there.
struct Moment
{
    int width, height;
    std::vector<u16> io = std::vector<u16>(512), palette = std::vector<u16>(512), vram = std::vector<u16>(0xC000), oam = std::vector<u16>(512, 0x0200);
    std::vector<u8> ram = std::vector<u8>(0x40000);
    std::vector<u32> frame = std::vector<u32>(240 * 160, FRAME_PIXEL), view = std::vector<u32>(VIEW_WIDTH * 160);

    Moment(int width, int height) : width(width), height(height)
    {
        for (int color = 1; color < 512; color++)
            palette[color] = (u16) (color * 37 & 0x7FFF);
        // Tile n is all color n, with 16 palettes for more of them
        for (int tile = 0; tile < 16; tile++)
        {
            std::fill_n(vram.begin() + tile * 16, 16, (u16) (tile * 0x1111));
            std::fill_n(vram.begin() + 0x8000 + tile * 16, 16, (u16) (tile * 0x1111));
        }
        io[0] = 0x1F40;
        u16 controls[4] = { 0x1C08, 0x1D03, 0x3E02, 0x3F01 };
        std::memcpy(&io[4], controls, sizeof(controls));
        u32 layerSize = width * height * 2;
        u32 header[4] = { (u32) (width | height << 8), 0x10, 0x10 + layerSize, 0x10 + 2 * layerSize };
        std::memcpy(&ram[0x11000], header, sizeof(header));
        for (int row = 0; row < height; row++)
            for (int column = 0; column < width; column++)
                setMap(2, column, row, mapTile(column, row));
    }

    u16 mapTile(int column, int row) const
    {
        if (column < 0 || column >= width || row < 0 || row >= height || (column == 0 && row == 0))
            return 0;
        int hash = (column * 7919 + row * 104729) % 1021;
        return (u16) ((hash % 15 + 1) | (hash / 15 % 16) << 12);
    }

    void setMap(int layer, int column, int row, u16 entry) { std::memcpy(&ram[0x11010 + ((layer - 1) * height + row) * width * 2 + column * 2], &entry, 2); }

    u16& shown(int layer, int column, int row) { return vram[(0x1C + layer) * 0x400 + (row & 31) * 32 + (column & 31)]; }

    // The screen's first pixel on the map
    void show(int x, int y)
    {
        int scrollX = x + 120 - width * 4, scrollY = y + 80 - height * 4;
        for (int layer = 1; layer < 4; layer++)
        {
            io[8 + layer * 2] = (u16) (scrollX & 0x1FF);
            io[9 + layer * 2] = (u16) (scrollY & 0x1FF);
        }
        for (int row = 0; row < 32; row++)
            for (int column = 0; column < 32; column++)
                shown(2, (scrollX >> 3) + column, (scrollY >> 3) + row) = mapTile((x >> 3) + column, (y >> 3) + row);
    }

    int color(int index) const
    {
        int red = palette[index] & 31, green = palette[index] >> 5 & 31, blue = palette[index] >> 10 & 31;
        return (red << 3 | red >> 2) | (green << 3 | green >> 2) << 8 | (blue << 3 | blue >> 2) << 16;
    }

    int mapColor(int x, int y) const
    {
        u16 tile = mapTile(x >> 3, y >> 3);
        return color(tile ? (tile & 0xF) | tile >> 12 << 4 : 0);
    }

    GameState::Scene draw()
    {
        BattleNetworkWide wide({ io.data(), palette.data(), vram.data(), oam.data(), ram.data() });
        wide.draw(frame.data(), view.data(), -SIDE, 0, VIEW_WIDTH, 160);
        return wide.getScene();
    }

    int at(int x, int y) const { return (int) view[y * VIEW_WIDTH + x + SIDE]; }

    bool isMapAroundFrame(int mapX, int mapY) const
    {
        for (int y = 0; y < 160; y++)
            for (int x = -SIDE; x < 240 + SIDE; x++)
            {
                bool isScreen = x >= 0 && x < 240;
                if (at(x, y) != (isScreen ? FRAME_PIXEL : mapColor(mapX + x, mapY + y)))
                    return false;
            }
        return true;
    }

    // 16x16, all of one color of the sprites' first palette
    void setSprite(int index, int x, int y, u16 color)
    {
        const u16 tile = 16 + index * 4;
        oam[index * 4] = (u16) (y & 0xFF);
        oam[index * 4 + 1] = (u16) ((x & 0x1FF) | 1 << 14);
        oam[index * 4 + 2] = tile;
        for (int i = 0; i < 4; i++)
            std::fill_n(vram.begin() + 0x8000 + (tile + i) * 16, 16, (u16) (color * 0x1111));
    }
};

TEST(BattleNetworkWide, theSidesShowTheMapWhereverTheScreenIs)
{
    // Wider and higher than the 256 pixels the scroll is sure within
    Moment moment(140, 94);
    for (int y = 0; y <= 94 * 8 - 160; y += 61)
        for (int x = 0; x <= 140 * 8 - 240; x += 37)
        {
            moment.show(x, y);
            CHECK_EQ((int) GameState::Field, (int) moment.draw());
            CHECK(moment.isMapAroundFrame(x, y));
        }
}

TEST(BattleNetworkWide, aroundARoomIsTheBackdropColor)
{
    Moment moment(62, 44);
    moment.show(-80, 137);
    CHECK_EQ((int) GameState::Field, (int) moment.draw());
    CHECK(moment.isMapAroundFrame(-80, 137));
}

TEST(BattleNetworkWide, aBackdropWithItsOwnScrollRepeats)
{
    Moment moment(140, 94);
    moment.show(296, 456);
    // BG1 is behind the map, so it needs a hole there: the map's own tiles are all gone
    for (int row = 0; row < 94; row++)
        for (int column = 0; column < 140; column++)
            moment.setMap(2, column, row, 0);
    std::fill_n(moment.vram.begin() + 0x1E * 0x400, 0x400, 0);
    std::fill_n(moment.vram.begin() + 0x1D * 0x400, 0x400, 3);
    moment.shown(1, 31, 0) = 5;
    moment.io[10] = 0;
    moment.io[11] = 0;
    moment.draw();
    CHECK_EQ(moment.color(5), moment.at(-1, 0));
    CHECK_EQ(moment.color(3), moment.at(-9, 0));
    CHECK_EQ(moment.color(3), moment.at(-1, 8));
}

TEST(BattleNetworkWide, aBattleHasOnlyItsBackdropAtTheSides)
{
    Moment moment(46, 36);
    moment.show(64, 64);
    for (int row = 0; row < 36; row++)
        for (int column = 0; column < 46; column++)
            moment.setMap(1, column, row, column || row ? 7 : 0);
    std::fill_n(moment.vram.begin() + 0x1D * 0x400, 0x400, 7);
    // The panels aren't the map's
    std::fill_n(moment.vram.begin() + 0x1E * 0x400, 0x400, 9);
    moment.io[14] = 392;
    CHECK_EQ((int) GameState::Battle, (int) moment.draw());
    CHECK_EQ(moment.color(7), moment.at(-1, 100));
    CHECK_EQ(moment.color(7), moment.at(240, 100));
    CHECK_EQ(FRAME_PIXEL, moment.at(0, 100));

    // A backdrop that moves
    moment.io[10] = 200;
    moment.io[11] = 90;
    CHECK_EQ((int) GameState::Battle, (int) moment.draw());
}

TEST(BattleNetworkWide, anEmptyScreenIsNotABattle)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    std::fill_n(moment.vram.begin() + 0x1E * 0x400, 0x400, 9);
    std::fill_n(moment.vram.begin() + 0x1D * 0x400, 0x400, 0);
    CHECK_EQ((int) GameState::Menu, (int) moment.draw());
}

TEST(BattleNetworkWide, anotherScreenHasBlackSidesThatFollowAFlash)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    std::fill_n(moment.vram.begin() + 0x1E * 0x400, 0x400, 9);
    CHECK_EQ((int) GameState::Menu, (int) moment.draw());
    CHECK_EQ(0, moment.at(-1, 0));
    CHECK_EQ(0, moment.at(240, 159));

    // To white, the whole screen
    moment.io[0x50 / 2] = 0xBF;
    moment.io[0x54 / 2] = 16;
    CHECK_EQ((int) GameState::Fade, (int) moment.draw());
    CHECK_EQ(0xFFFFFF, moment.at(-1, 0));
}

TEST(BattleNetworkWide, theSidesFadeWithTheScreen)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    moment.io[0x50 / 2] = 0xFF;
    moment.io[0x54 / 2] = 8;
    CHECK_EQ((int) GameState::Fade, (int) moment.draw());
    int bright = moment.mapColor(99, 60);
    CHECK_EQ((bright >> 1) & 0x7F7F7F, moment.at(-1, 0));
}

TEST(BattleNetworkWide, aSpritePastAnEdgeIsAtTheNearerOne)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    moment.setSprite(0, -18, 40, 4);
    moment.setSprite(1, 244, 40, 12);
    moment.draw();
    CHECK_EQ(moment.color(256 + 4), moment.at(-18, 40));
    CHECK_EQ(moment.color(256 + 4), moment.at(-3, 47));
    CHECK_EQ(moment.mapColor(98, 100), moment.at(-2, 40));
    CHECK_EQ(moment.color(256 + 12), moment.at(244, 40));
    CHECK_EQ(moment.mapColor(343, 100), moment.at(243, 40));
}

TEST(BattleNetworkWide, aViewBesideTheScreenIsAllMap)
{
    Moment moment(140, 94);
    moment.show(296, 456);
    BattleNetworkWide wide({ moment.io.data(), moment.palette.data(), moment.vram.data(), moment.oam.data(), moment.ram.data() });
    for (auto [left, top] : { std::pair(-300, 20), std::pair(250, 20), std::pair(-20, -200), std::pair(-20, 170) })
    {
        wide.draw(moment.frame.data(), moment.view.data(), left, top, VIEW_WIDTH, 30);
        int wrong = 0;
        for (int y = 0; y < 30; y++)
            for (int x = 0; x < VIEW_WIDTH; x++)
                wrong += (int) moment.view[y * VIEW_WIDTH + x] != moment.mapColor(296 + left + x, 456 + top + y);
        CHECK_EQ(0, wrong);
    }
}

TEST(BattleNetworkWide, aClearSpritePixelInFrontGivesItsPriority)
{
    // The first sprite is behind BG2, the second one in front of it, but clear
    Moment moment(62, 44);
    moment.show(100, 60);
    moment.setSprite(0, 244, 40, 4);
    moment.oam[2] |= 3 << 10;
    moment.draw();
    CHECK_EQ(moment.mapColor(344, 100), moment.at(244, 40));
    moment.setSprite(1, 244, 40, 0);
    moment.draw();
    CHECK_EQ(moment.color(256 + 4), moment.at(244, 40));
}

TEST(BattleNetworkWide, aBrokenMapHeaderIsNotRead)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    moment.ram[0x11001] = 255;
    CHECK_EQ((int) GameState::Menu, (int) moment.draw());
    // The largest map would end past the RAM
    std::fill(moment.ram.begin(), moment.ram.end(), 0);
    std::fill(moment.vram.begin(), moment.vram.end(), 0);
    u32 header[4] = { 0xFFFF, 0x10, 0x10 + 255 * 255 * 2, 0x10 + 255 * 255 * 4 };
    std::memcpy(&moment.ram[0x11000], header, sizeof(header));
    CHECK_EQ((int) GameState::Menu, (int) moment.draw());
    std::fill(moment.ram.begin(), moment.ram.end(), 0xFF);
    CHECK_EQ((int) GameState::Menu, (int) moment.draw());
    std::fill(moment.ram.begin(), moment.ram.end(), 0);
    CHECK_EQ((int) GameState::Menu, (int) moment.draw());
}

TEST(BattleNetworkWide, onlyTheKnownRomIsKnown)
{
    CHECK(BattleNetworkWide::isKnown(0x1D347971));
    CHECK(!BattleNetworkWide::isKnown(0x1D347970));
}

}
