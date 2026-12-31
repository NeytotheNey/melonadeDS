// The app's BattleNetworkWide: the Mega Man Battle Network games' scene past the 240x160 screen, on a made-up map
#include "Test.h"
#include "BattleNetworkWide.h"
#include "companion/BattleNetworkChips.h"
#include "companion/BattleNetworkCompanion.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

namespace Tests
{

using namespace MelonDSAndroid;
using melonDS::s32;
using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

static constexpr int VIEW_WIDTH = 284;
static constexpr int SIDE = (VIEW_WIDTH - 240) / 2;
static constexpr int FRAME_PIXEL = 0x123456;

struct GameMap
{
    u32 romCrc32;
    u32 address;
    int layers;
};
static constexpr GameMap FIRST_GAME = { 0x1D347971, 0x11000, 3 };
static constexpr GameMap SECOND_GAME = { 0x6D961F82, 0x11000, 3 };
static constexpr GameMap THIRD_GAME = { 0x23D0A981, 0x10800, 3 };
static constexpr GameMap FOURTH_GAME = { 0x2120695C, 0x14000, 2 };

// A map of plain tiles, each of one color, in the room setup: the map's layers scroll together. Only BG2 has colors; the others are empty but for what a test puts there.
struct Moment
{
    int width, height;
    GameMap game;
    std::vector<u16> io = std::vector<u16>(512), palette = std::vector<u16>(512), vram = std::vector<u16>(0xC000), oam = std::vector<u16>(512, 0x0200);
    std::vector<u8> ram = std::vector<u8>(0x40000);
    std::vector<u32> frame = std::vector<u32>(240 * 160, FRAME_PIXEL), view = std::vector<u32>(VIEW_WIDTH * 160);

    Moment(int width, int height, GameMap game = FIRST_GAME) : width(width), height(height), game(game)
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
        u32 entries = 4 + game.layers * 4;
        u32 header[4] = { (u32) (width | height << 8), entries, entries + layerSize, entries + 2 * layerSize };
        std::memcpy(&ram[game.address], header, entries);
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

    void setMap(int layer, int column, int row, u16 entry) { std::memcpy(&ram[game.address + 4 + game.layers * 4 + ((layer - 1) * height + row) * width * 2 + column * 2], &entry, 2); }

    u16& shown(int layer, int column, int row) { return vram[(0x1C + layer) * 0x400 + (row & 31) * 32 + (column & 31)]; }

    // The screen's first pixel on the map
    void show(int x, int y)
    {
        int scrollX = x + 120 - width * 4, scrollY = y + 80 - height * 4;
        for (int layer = 1; layer <= game.layers; layer++)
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
        BattleNetworkWide wide(game.romCrc32, { io.data(), palette.data(), vram.data(), oam.data(), ram.data() });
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

    // A battle's panels: BG2 is tile 9 in 30 columns from [firstRow] on, and tile 8 around them
    void showPanels(int firstRow)
    {
        for (int row = 0; row < 32; row++)
            for (int column = 0; column < 32; column++)
                shown(2, column, row) = column < 30 && row >= firstRow && row < 19 ? 9 : 8;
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

TEST(BattleNetworkWide, theFloorAloneIsEnoughToFindThePlace)
{
    // The layers over it are empty, so they fit everywhere
    Moment moment(140, 94);
    moment.show(552, 456);
    for (int row = 0; row < 94; row++)
        for (int column = 0; column < 140; column++)
        {
            moment.setMap(1, column, row, moment.mapTile(column, row));
            moment.setMap(2, column, row, 0);
        }
    std::copy_n(moment.vram.begin() + 0x1E * 0x400, 0x400, moment.vram.begin() + 0x1D * 0x400);
    std::fill_n(moment.vram.begin() + 0x1E * 0x400, 0x400, 0);
    CHECK_EQ((int) GameState::Field, (int) moment.draw());
    CHECK(moment.isMapAroundFrame(552, 456));
}

TEST(BattleNetworkWide, aBackdropWithTheMapsScrollIsNotTheFloor)
{
    Moment moment(140, 94);
    moment.show(296, 456);
    // 100 tiles that aren't the map's, in front so that the sides show them
    moment.io[5] = 0x1D00;
    for (int i = 0; i < 100; i++)
        moment.shown(1, (moment.io[10] >> 3) + i % 5, (moment.io[11] >> 3) + i / 5) = 5;
    CHECK_EQ((int) GameState::Field, (int) moment.draw());
    CHECK_EQ(moment.color(5), moment.at(256, 0));
}

TEST(BattleNetworkWide, aHundredOtherTilesInOneLayerStillFit)
{
    // In the fourth game BG1 is always the map's, too
    for (int layer : { 1, 2 })
    {
        Moment moment(140, 94, layer == 1 ? FOURTH_GAME : FIRST_GAME);
        moment.show(296, 456);
        if (layer == 2)
            moment.io[10] = 0;
        for (int i = 0; i < 100; i++)
            moment.shown(layer, (moment.io[12] >> 3) + 5 + i % 10, (moment.io[13] >> 3) + i / 10) = 15;
        CHECK_EQ((int) GameState::Field, (int) moment.draw());
        CHECK(moment.isMapAroundFrame(296, 456));
    }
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

TEST(BattleNetworkWide, everyGamesMapIsFound)
{
    for (GameMap game : { FIRST_GAME, SECOND_GAME, THIRD_GAME, FOURTH_GAME })
    {
        Moment moment(140, 94, game);
        moment.show(296, 456);
        CHECK_EQ((int) GameState::Field, (int) moment.draw());
        CHECK(moment.isMapAroundFrame(296, 456));
    }
}

TEST(BattleNetworkWide, theFourthGamesBackdropIsBG3)
{
    Moment moment(140, 94, FOURTH_GAME);
    moment.show(-80, 456);
    std::fill_n(moment.vram.begin() + 0x1F * 0x400, 0x400, 5);
    // Behind the map
    moment.io[7] = 0x3F03;
    CHECK_EQ((int) GameState::Field, (int) moment.draw());
    CHECK_EQ(moment.color(5), moment.at(-1, 0));
    CHECK_EQ(moment.mapColor(160, 456), moment.at(240, 0));

    // Its rooms have it off
    moment.io[0] = 0x1740;
    CHECK_EQ((int) GameState::Field, (int) moment.draw());
    CHECK(moment.isMapAroundFrame(-80, 456));
}

TEST(BattleNetworkWide, theOtherGamesNeedAllLayers)
{
    Moment moment(140, 94, THIRD_GAME);
    moment.show(296, 456);
    moment.io[0] = 0x1740;
    CHECK_EQ((int) GameState::Menu, (int) moment.draw());
}

TEST(BattleNetworkWide, aBattleHasOnlyItsBackdropAtTheSides)
{
    for (GameMap game : { FIRST_GAME, SECOND_GAME, THIRD_GAME, FOURTH_GAME })
    {
        Moment moment(140, 94, game);
        moment.show(296, 456);
        std::fill_n(moment.vram.begin() + 0x1D * 0x400, 0x400, 7);
        moment.showPanels(game.romCrc32 == FIRST_GAME.romCrc32 ? 7 : 9);
        CHECK_EQ((int) GameState::Battle, (int) moment.draw());
        CHECK_EQ(moment.color(7), moment.at(-1, 100));
        CHECK_EQ(moment.color(7), moment.at(240, 100));
        CHECK_EQ(FRAME_PIXEL, moment.at(0, 100));

        // A backdrop that moves, and broken panels
        moment.io[10] = 200;
        moment.io[11] = 90;
        moment.shown(1, 24, 11) = 5;
        for (int column = 5; column < 20; column++)
            moment.shown(2, column, 12) = 8;
        CHECK_EQ((int) GameState::Battle, (int) moment.draw());
        CHECK_EQ(moment.color(5), moment.at(-8, 0));
        CHECK_EQ(moment.color(7), moment.at(-9, 0));
    }
}

TEST(BattleNetworkWide, aLayerThatIsNotOnlyPanelsIsNotABattle)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    for (auto [column, row] : { std::pair(30, 12), std::pair(0, 19), std::pair(29, 6) })
    {
        moment.showPanels(9);
        moment.shown(2, column, row) = 9;
        CHECK_EQ((int) GameState::Menu, (int) moment.draw());
    }
    // A few tiles, and nothing at all
    for (int firstRow : { 16, 19 })
    {
        moment.showPanels(firstRow);
        CHECK_EQ((int) GameState::Menu, (int) moment.draw());
    }
}

TEST(BattleNetworkWide, aWindowThatHidesNothingIsAllowed)
{
    Moment moment(62, 44, FOURTH_GAME);
    moment.showPanels(9);
    moment.io[0] = 0x7F60;
    moment.io[0x48 / 2] = moment.io[0x4A / 2] = 0x3F3F;
    CHECK_EQ((int) GameState::Battle, (int) moment.draw());
    for (int window : { 0x48 / 2, 0x4A / 2 })
    {
        moment.io[window] = 0x3F3B;
        CHECK_EQ((int) GameState::Menu, (int) moment.draw());
        moment.io[window] = 0x3F3F;
    }
}

TEST(BattleNetworkWide, withNoLayerOnTheSidesAreTheBackdropColor)
{
    Moment moment(62, 44);
    moment.palette[0] = 0x7FFF;
    moment.io[0] = 0x0040;
    CHECK_EQ((int) GameState::Fade, (int) moment.draw());
    CHECK_EQ(0xFFFFFF, moment.at(-1, 0));
    CHECK_EQ(FRAME_PIXEL, moment.at(0, 0));
}

TEST(BattleNetworkWide, aForcedBlankOrAnotherModeIsAnotherScreen)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    for (int display : { 0x1FC0, 0x1F41, 0x00C0 })
    {
        moment.io[0] = (u16) display;
        CHECK_EQ((int) GameState::Menu, (int) moment.draw());
    }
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
    BattleNetworkWide wide(moment.game.romCrc32, { moment.io.data(), moment.palette.data(), moment.vram.data(), moment.oam.data(), moment.ram.data() });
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

TEST(BattleNetworkWide, onlyTheKnownRomsAreKnown)
{
    for (GameMap game : { FIRST_GAME, SECOND_GAME, THIRD_GAME, FOURTH_GAME })
        CHECK(BattleNetworkWide::isKnown(game.romCrc32));
    CHECK(!BattleNetworkWide::isKnown(0x1D347970));
}

static std::unique_ptr<GbaCompanion> makeCompanion(const Moment& moment)
{
    return GbaCompanion::create(moment.game.romCrc32, nullptr, 0);
}

static std::vector<s32> updateCompanion(GbaCompanion& companion, const Moment& moment)
{
    companion.ask();
    companion.update({ moment.io.data(), moment.palette.data(), moment.vram.data(), moment.oam.data(), moment.ram.data() });
    return companion.ask();
}

static s32 updateValue(GbaCompanion& companion, const Moment& moment, BattleNetworkCompanion::Value value)
{
    return updateCompanion(companion, moment)[value];
}

// The pixels of the companion's map that aren't the moment's, or -1 if it isn't drawn
static int countWrongMapPixels(const GbaCompanion& companion, int mapId, const Moment& moment)
{
    const int width = moment.width * 8;
    std::vector<u32> pixels((size_t) width * moment.height * 8);
    if (!companion.drawPicture(BattleNetworkCompanion::MAP, mapId, pixels.data(), pixels.size()))
        return -1;
    int wrong = 0;
    for (int i = 0; i < (int) pixels.size(); i++)
    {
        const u32 color = (u32) moment.mapColor(i % width, i / width);
        wrong += pixels[i] != (0xFF000000 | (color & 0xFF) << 16 | (color & 0xFF00) | color >> 16);
    }
    return wrong;
}

TEST(BattleNetworkCompanion, itDrawsTheWholeMapAndFollowsThePlace)
{
    Moment moment(140, 94);
    moment.show(296, 456);
    const auto companion = makeCompanion(moment);
    auto status = updateCompanion(*companion, moment);
    CHECK_EQ(1, status[BattleNetworkCompanion::MAP_ID]);
    CHECK_EQ(140 * 8, status[BattleNetworkCompanion::MAP_WIDTH]);
    CHECK_EQ(94 * 8, status[BattleNetworkCompanion::MAP_HEIGHT]);
    CHECK_EQ(0, countWrongMapPixels(*companion, 1, moment));
    CHECK_EQ(-1, countWrongMapPixels(*companion, 2, moment));

    moment.show(300, 460);
    status = updateCompanion(*companion, moment);
    CHECK_EQ(1, status[BattleNetworkCompanion::MAP_ID]);
    CHECK_EQ(300, status[BattleNetworkCompanion::PLACE_X]);
    CHECK_EQ(460, status[BattleNetworkCompanion::PLACE_Y]);
}

TEST(BattleNetworkCompanion, itLeavesOutABackdropWithAScrollOfItsOwn)
{
    Moment moment(140, 94);
    moment.show(296, 456);
    // As on the net: the backdrop's 32x32 tiles are the map's first ones in BG1
    for (int row = 0; row < 32; row++)
        for (int column = 0; column < 32; column++)
        {
            moment.setMap(1, column, row, 5);
            moment.shown(1, column, row) = 5;
        }
    moment.io[10] = 7;
    const auto companion = makeCompanion(moment);
    CHECK_EQ(1, updateValue(*companion, moment, BattleNetworkCompanion::MAP_ID));
    CHECK_EQ(0, countWrongMapPixels(*companion, 1, moment));
}

TEST(BattleNetworkCompanion, aFadeKeepsTheMapAndTheNextMomentTakesItsColors)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    const auto companion = makeCompanion(moment);
    updateCompanion(*companion, moment);
    const Moment before = moment;
    moment.io[0x50 / 2] = 0xFF;
    moment.io[0x54 / 2] = 8;
    moment.palette[1] ^= 0x7FFF;
    CHECK_EQ(1, updateValue(*companion, moment, BattleNetworkCompanion::MAP_ID));
    CHECK_EQ(0, countWrongMapPixels(*companion, 1, before));
    moment.io[0x54 / 2] = 0;
    CHECK_EQ(2, updateValue(*companion, moment, BattleNetworkCompanion::MAP_ID));
    CHECK_EQ(0, countWrongMapPixels(*companion, 2, moment));
}

TEST(BattleNetworkCompanion, aBattleHasItsOwnHp)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    const u16 lasting[2] = { 80, 100 }, battle[2] = { 35, 100 };
    const u32 zenny = 70000;
    std::memcpy(&moment.ram[0x22C], lasting, sizeof(lasting));
    std::memcpy(&moment.ram[0x66D0], battle, sizeof(battle));
    std::memcpy(&moment.ram[0x284], &zenny, sizeof(zenny));
    const auto companion = makeCompanion(moment);
    auto status = updateCompanion(*companion, moment);
    CHECK_EQ(80, status[BattleNetworkCompanion::HP]);
    CHECK_EQ(100, status[BattleNetworkCompanion::MAX_HP]);
    CHECK_EQ(70000, status[BattleNetworkCompanion::ZENNY]);

    moment.showPanels(9);
    status = updateCompanion(*companion, moment);
    CHECK_EQ(35, status[BattleNetworkCompanion::HP]);
    CHECK_EQ(1, status[BattleNetworkCompanion::MAP_ID]);
    CHECK_EQ(100, status[BattleNetworkCompanion::PLACE_X]);
}

TEST(BattleNetworkCompanion, theFolderIsKnownOutsideABattleToo)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    const u8 folder[4] = { 14, 13, 0, 0 };
    std::memcpy(&moment.ram[0x1C0], folder, sizeof(folder));
    moment.ram[0x1C0 + 58] = 82;
    moment.ram[0x1C0 + 59] = 5;
    const auto companion = makeCompanion(moment);
    auto status = updateCompanion(*companion, moment);
    CHECK_EQ(14, status[BattleNetworkCompanion::FOLDER] & 0xFF);
    CHECK_EQ(13, status[BattleNetworkCompanion::FOLDER] >> 8);
    CHECK_EQ(0, status[BattleNetworkCompanion::FOLDER + 1] & 0xFF);
    CHECK_EQ(82, status[BattleNetworkCompanion::FOLDER + 29] & 0xFF);
    CHECK_EQ(5, status[BattleNetworkCompanion::FOLDER + 29] >> 8);
}

// A battle's list of the folder slots from the last to the first, but without [used]
static void dealFolder(Moment& moment, std::initializer_list<int> used)
{
    std::fill_n(moment.ram.begin() + 0x4910, 30, 0xFF);
    u8* next = &moment.ram[0x4910];
    for (int slot = 29; slot >= 0; slot--)
        if (std::find(used.begin(), used.end(), slot) == used.end())
            *next++ = (u8) slot;
}

TEST(BattleNetworkCompanion, usedChipsAreTheOnesABattlesListMisses)
{
    // Its first moment is in the middle of a battle, as after loading a state
    Moment moment(62, 44);
    moment.showPanels(7);
    dealFolder(moment, { 0, 13, 29 });
    const auto companion = makeCompanion(moment);
    CHECK_EQ(1 << 0 | 1 << 13 | 1 << 29, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
    dealFolder(moment, {});
    CHECK_EQ(0, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
    std::fill_n(moment.ram.begin() + 0x4910, 30, 0xFF);
    CHECK_EQ((1 << 30) - 1, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
}

TEST(BattleNetworkCompanion, theLastBattlesListDoesNotShowOutsideABattleOrInTheFadeToTheNextOne)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    dealFolder(moment, { 3, 4 });
    const auto companion = makeCompanion(moment);
    CHECK_EQ(0, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
    moment.showPanels(7);
    moment.io[0x50 / 2] = 0xFF;
    moment.io[0x54 / 2] = 8;
    CHECK_EQ(0, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
}

TEST(BattleNetworkCompanion, usedChipsStayThroughAFadeInTheBattleAndEndWithIt)
{
    Moment moment(62, 44);
    moment.showPanels(7);
    dealFolder(moment, { 3 });
    const auto companion = makeCompanion(moment);
    CHECK_EQ(1 << 3, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
    moment.io[0x50 / 2] = 0xFF;
    moment.io[0x54 / 2] = 8;
    CHECK_EQ(1 << 3, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
    moment.io[0x54 / 2] = 0;
    moment.show(100, 60);
    CHECK_EQ(0, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
}

TEST(BattleNetworkCompanion, aBattleLastsUntilTheFieldShows)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    const auto companion = makeCompanion(moment);
    const u16 brightness = moment.io[0x54 / 2];
    auto fade = [&](bool isOn)
    {
        moment.io[0x50 / 2] = 0xFF;
        moment.io[0x54 / 2] = isOn ? 8 : brightness;
    };
    CHECK(!updateValue(*companion, moment, BattleNetworkCompanion::IS_IN_BATTLE));
    fade(true);
    CHECK(!updateValue(*companion, moment, BattleNetworkCompanion::IS_IN_BATTLE));
    moment.showPanels(7);
    CHECK(!updateValue(*companion, moment, BattleNetworkCompanion::IS_IN_BATTLE));
    fade(false);
    CHECK(updateValue(*companion, moment, BattleNetworkCompanion::IS_IN_BATTLE));
    // A fade and another screen after it, as in a game over
    fade(true);
    CHECK(updateValue(*companion, moment, BattleNetworkCompanion::IS_IN_BATTLE));
    fade(false);
    const u16 display = std::exchange(moment.io[0], (u16) 0x1F41);
    CHECK(updateValue(*companion, moment, BattleNetworkCompanion::IS_IN_BATTLE));
    moment.io[0] = display;
    moment.show(100, 60);
    CHECK(!updateValue(*companion, moment, BattleNetworkCompanion::IS_IN_BATTLE));
}

TEST(BattleNetworkCompanion, aListThatIsNoShuffledFolderUsesNoChips)
{
    Moment moment(62, 44);
    moment.showPanels(7);
    const auto companion = makeCompanion(moment);
    // All of it slot 0
    CHECK_EQ(0, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
    dealFolder(moment, { 3 });
    moment.ram[0x4910] = 30;
    CHECK_EQ(0, updateValue(*companion, moment, BattleNetworkCompanion::USED_SLOTS));
}

// The first game's
static constexpr BattleNetworkChips::Addresses CHIP_ADDRESSES = { 0x7D70, 0x638614, 0x69D57C, 0x69E310 };

// A ROM with one made-up chip, id 7: "Ab-9" with damage 260, an icon all of color 3 and a picture whose second tile starts with colors 1 and 2
static std::vector<u8> makeChipRom()
{
    std::vector<u8> rom(0x700000);
    auto put = [&rom](u32 offset, std::initializer_list<u8> bytes) { std::copy(bytes.begin(), bytes.end(), rom.begin() + offset); };
    const u32 entry = 0x7D70 + 7 * 28;
    put(entry + 12, { 0x04, 0x01 });
    put(entry + 16, { 0x00, 0x00, 0x10, 0x08, 0x00, 0x00, 0x20, 0x08, 0x00, 0x00, 0x30, 0x08 });
    std::fill_n(rom.begin() + 0x100000, 128, 0x33);
    rom[0x200020] = 0x21;
    // Blue, red and green
    put(0x638614 + 6, { 0x00, 0x7C });
    put(0x300002, { 0x1F, 0x00, 0xE0, 0x03 });
    put(0x69D57C + 14, { 0x00, 0x02 });
    put(0x69D57C + 0x200, { 95, 122, 0x5E, 10, 0xE7, 95 });
    put(0x69E310 + 14, { 0x00, 0x02 });
    put(0x69E310 + 0x200, { 1, 0, 0xE5, 0x3D, 0xE8, 0xE5, 0x77, 0xF0, 0xE5, 0x00, 0xE7 });
    return rom;
}

TEST(BattleNetworkChips, aChipsTextsAndPicturesAreDecoded)
{
    std::vector<u8> rom = makeChipRom();
    const BattleNetworkChips chips(CHIP_ADDRESSES, rom.data(), rom.size());
    // The chips don't need it any more
    std::fill(rom.begin(), rom.end(), 0xFF);
    const BattleNetworkChips::Chip& chip = *chips.getChip(7);
    CHECK(chip.name == "Ab-9");
    // Codes without a character are left out
    CHECK(chip.description == "0 =\n!");
    CHECK_EQ(260, chip.damage);

    std::vector<u32> icon(16 * 16), picture(64 * 56);
    CHECK(chips.drawIcon(7, icon.data(), icon.size()));
    CHECK(icon == std::vector<u32>(16 * 16, 0xFF0000FF));
    CHECK(chips.drawPicture(7, picture.data(), picture.size()));
    CHECK_EQ((int) 0xFFFF0000, (int) picture[8]);
    CHECK_EQ((int) 0xFF00FF00, (int) picture[9]);
    CHECK_EQ((int) 0xFF000000, (int) picture[10]);
}

TEST(BattleNetworkChips, whatIsOutsideTheRomIsLeftEmpty)
{
    std::vector<u8> rom = makeChipRom();
    // The picture would end one byte past the ROM, the icon's pointer is to the RAM, and a text never ends
    const u32 picture = 0x08000000 + (u32) rom.size() - 64 * 56 / 2 + 1, icon = 0x02000000;
    std::memcpy(&rom[0x7D70 + 7 * 28 + 20], &picture, sizeof(picture));
    std::memcpy(&rom[0x7D70 + 7 * 28 + 16], &icon, sizeof(icon));
    std::fill(rom.end() - 64 * 56, rom.end(), 0x11);
    std::fill_n(rom.begin() + 0x69D57C + 0x200, 0x400, 95);
    const BattleNetworkChips chips(CHIP_ADDRESSES, rom.data(), rom.size());
    CHECK(chips.getChip(7)->picture == decltype(BattleNetworkChips::Chip::picture) {});
    CHECK(chips.getChip(7)->icon == decltype(BattleNetworkChips::Chip::icon) {});
    CHECK_EQ(64, (int) chips.getChip(7)->name.size());

    CHECK(chips.getChip(-1) == nullptr);
    CHECK(chips.getChip(240) == nullptr);
    for (size_t size : { (size_t) 0, (size_t) 0x7D70 + 200, (size_t) 0x69D57C + 0x202 })
        CHECK(BattleNetworkChips(CHIP_ADDRESSES, rom.data(), size).getChip(239) != nullptr);
}

TEST(GbaCompanion, onlyAKnownGameHasOne)
{
    const auto companion = GbaCompanion::create(FIRST_GAME.romCrc32, nullptr, 0);
    CHECK(companion != nullptr);
    CHECK_EQ(1, companion->getId());
    CHECK_EQ(BattleNetworkCompanion::VALUE_COUNT, (int) companion->ask().size());
    CHECK(GbaCompanion::create(SECOND_GAME.romCrc32, nullptr, 0) == nullptr);
}

TEST(BattleNetworkCompanion, itHasOnlyItsOwnPicturesAndTexts)
{
    const std::vector<u8> rom = makeChipRom();
    const auto companion = GbaCompanion::create(FIRST_GAME.romCrc32, rom.data(), rom.size());
    using Companion = BattleNetworkCompanion;
    CHECK(companion->getText(Companion::CHIP_NAME, 7) == "Ab-9");
    CHECK(companion->getText(Companion::CHIP_DESCRIPTION, 7) == "0 =\n!");
    CHECK(companion->getText(Companion::CHIP_DAMAGE, 7) == "260");
    CHECK(companion->getText(Companion::CHIP_DAMAGE, 8) == "");
    std::vector<u32> pixels(64 * 56);
    CHECK(companion->drawPicture(Companion::CHIP_ICON, 7, pixels.data(), 16 * 16));
    CHECK_EQ((int) 0xFF0000FF, (int) pixels[0]);
    CHECK(companion->drawPicture(Companion::CHIP_PICTURE, 7, pixels.data(), pixels.size()));
    CHECK_EQ((int) 0xFFFF0000, (int) pixels[8]);

    for (int id : { -1, 240 })
    {
        CHECK(!companion->getText(Companion::CHIP_NAME, id));
        CHECK(!companion->drawPicture(Companion::CHIP_ICON, id, pixels.data(), 16 * 16));
        CHECK(!companion->drawPicture(Companion::CHIP_PICTURE, id, pixels.data(), pixels.size()));
    }
    CHECK(!companion->drawPicture(Companion::CHIP_ICON, 7, pixels.data(), 16 * 16 - 1));
    CHECK(!companion->drawPicture(Companion::CHIP_PICTURE, 7, pixels.data(), 16 * 16));
    for (int kind : { -1, 3 })
    {
        CHECK(!companion->getText(kind, 7));
        CHECK(!companion->drawPicture(kind, 7, pixels.data(), pixels.size()));
    }
}

TEST(BattleNetworkCompanion, itReadsNothingUntilAsked)
{
    Moment moment(62, 44);
    moment.show(100, 60);
    const auto companion = makeCompanion(moment);
    companion->update({ moment.io.data(), moment.palette.data(), moment.vram.data(), moment.oam.data(), moment.ram.data() });
    const auto values = companion->ask();
    CHECK_EQ(0, values[BattleNetworkCompanion::MAP_ID]);
    CHECK_EQ(-1, countWrongMapPixels(*companion, 0, moment));
}

}
