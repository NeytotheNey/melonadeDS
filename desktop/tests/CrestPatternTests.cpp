// The crest (ui/CrestPattern) against the app's CrestPatternTest, whose expected paths come from the mockup, and CrestSeedTest
#include <algorithm>
#include <string>
#include <vector>

#include "Library.h"
#include "Test.h"
#include "ui/CrestPattern.h"

namespace Tests
{

using namespace Ui;

namespace
{

const std::string GAME_CODE_STRONG =
    "M20 10L30 20L20 20ZM120 10L120 20L110 20ZM20 20L30 30L20 30ZM120 20L120 30L110 30ZM50 20L60 20L50 30ZM80 20L90 20L90 30ZM20 30h10v"
    "10h-10zM110 30h10v10h-10zM30 30h10v10h-10zM100 30h10v10h-10zM40 30L50 30L50 40ZM90 30L100 30L90 40ZM50 30h10v10h-10zM80 30h10v10h-"
    "10zM10 40h10v10h-10zM120 40h10v10h-10zM40 40L40 50L30 50ZM100 40L110 50L100 50ZM40 40L50 40L40 50ZM90 40L100 40L100 50ZM50 40h10v1"
    "0h-10zM80 40h10v10h-10zM70 40L70 50L60 50ZM70 40L80 50L70 50ZM0 50h10v10h-10zM130 50h10v10h-10zM10 50h10v10h-10zM120 50h10v10h-10z"
    "M50 50L60 50L50 60ZM80 50L90 50L90 60ZM60 50L70 50L70 60ZM70 50L80 50L70 60ZM0 60h10v10h-10zM130 60h10v10h-10zM10 60h10v10h-10zM12"
    "0 60h10v10h-10zM30 60L40 60L30 70ZM100 60L110 60L110 70ZM60 60L70 60L70 70ZM70 60L80 60L70 70ZM0 70h10v10h-10zM130 70h10v10h-10zM2"
    "0 70h10v10h-10zM110 70h10v10h-10zM30 70L40 70L30 80ZM100 70L110 70L110 80ZM70 70L70 80L60 80ZM70 70L80 80L70 80ZM0 80h10v10h-10zM1"
    "30 80h10v10h-10zM10 80h10v10h-10zM120 80h10v10h-10zM40 80L40 90L30 90ZM100 80L110 90L100 90ZM50 80L50 90L40 90ZM90 80L100 90L90 90"
    "ZM50 80h10v10h-10zM80 80h10v10h-10zM60 80h10v10h-10zM70 80h10v10h-10zM10 90L20 90L20 100ZM120 90L130 90L120 100ZM20 90h10v10h-10zM"
    "110 90h10v10h-10zM30 90h10v10h-10zM100 90h10v10h-10zM40 90h10v10h-10zM90 90h10v10h-10zM10 100L20 100L10 110ZM120 100L130 100L130 1"
    "10ZM20 100h10v10h-10zM110 100h10v10h-10zM30 100h10v10h-10zM100 100h10v10h-10zM60 100L60 110L50 110ZM80 100L90 110L80 110ZM60 100L7"
    "0 100L70 110ZM70 100L80 100L70 110ZM20 110h10v10h-10zM110 110h10v10h-10zM30 110L40 120L30 120ZM110 110L110 120L100 120ZM20 120h10v"
    "10h-10zM110 120h10v10h-10zM50 130h10v10h-10zM80 130h10v10h-10z";
const std::string GAME_CODE_FAINT =
    "M30 10h10v10h-10zM100 10h10v10h-10zM70 10L70 20L60 20ZM70 10L80 20L70 20ZM10 20L20 20L20 30ZM120 20L130 20L120 30ZM0 40L10 50L0 50"
    "ZM140 40L140 50L130 50ZM20 60h10v10h-10zM110 60h10v10h-10zM50 60h10v10h-10zM80 60h10v10h-10zM50 70h10v10h-10zM80 70h10v10h-10zM20 "
    "80h10v10h-10zM110 80h10v10h-10zM50 90h10v10h-10zM80 90h10v10h-10zM40 110h10v10h-10zM90 110h10v10h-10zM50 120L60 120L60 130ZM80 120"
    "L90 120L80 130ZM40 130h10v10h-10zM90 130h10v10h-10zM60 130L70 140L60 140ZM80 130L80 140L70 140Z";
const std::string HASH_STRONG =
    "M40 0h10v10h-10zM90 0h10v10h-10zM50 0h10v10h-10zM80 0h10v10h-10zM10 20h10v10h-10zM120 20h10v10h-10zM40 20L50 20L50 30ZM90 20L100 2"
    "0L90 30ZM50 20L60 20L50 30ZM80 20L90 20L90 30ZM60 20h10v10h-10zM70 20h10v10h-10zM10 30h10v10h-10zM120 30h10v10h-10zM60 30h10v10h-1"
    "0zM70 30h10v10h-10zM10 40h10v10h-10zM120 40h10v10h-10zM30 40h10v10h-10zM100 40h10v10h-10zM40 40L50 40L50 50ZM90 40L100 40L90 50ZM5"
    "0 40h10v10h-10zM80 40h10v10h-10zM60 40h10v10h-10zM70 40h10v10h-10zM10 50h10v10h-10zM120 50h10v10h-10zM50 50h10v10h-10zM80 50h10v10"
    "h-10zM60 50h10v10h-10zM70 50h10v10h-10zM60 60h10v10h-10zM70 60h10v10h-10zM0 70h10v10h-10zM130 70h10v10h-10zM20 70L20 80L10 80ZM120"
    " 70L130 80L120 80ZM60 70h10v10h-10zM70 70h10v10h-10zM10 90L10 100L0 100ZM130 90L140 100L130 100ZM40 90h10v10h-10zM90 90h10v10h-10z"
    "M50 90h10v10h-10zM80 90h10v10h-10zM60 90h10v10h-10zM70 90h10v10h-10zM30 100h10v10h-10zM100 100h10v10h-10zM40 100h10v10h-10zM90 100"
    "h10v10h-10zM10 110h10v10h-10zM120 110h10v10h-10zM30 110L40 110L40 120ZM100 110L110 110L100 120ZM50 110L50 120L40 120ZM90 110L100 1"
    "20L90 120ZM50 110h10v10h-10zM80 110h10v10h-10zM60 110h10v10h-10zM70 110h10v10h-10zM20 120L30 130L20 130ZM120 120L120 130L110 130ZM"
    "30 120L40 130L30 130ZM110 120L110 130L100 130ZM50 120h10v10h-10zM80 120h10v10h-10zM60 120L70 120L70 130ZM70 120L80 120L70 130ZM40 "
    "130L50 130L50 140ZM90 130L100 130L90 140ZM50 130h10v10h-10zM80 130h10v10h-10zM70 130L70 140L60 140ZM70 130L80 140L70 140Z";
const std::string HASH_FAINT =
    "M60 10h10v10h-10zM70 10h10v10h-10zM20 20L30 30L20 30ZM120 20L120 30L110 30ZM20 30h10v10h-10zM110 30h10v10h-10zM40 30h10v10h-10zM90"
    " 30h10v10h-10zM0 60h10v10h-10zM130 60h10v10h-10zM40 60h10v10h-10zM90 60h10v10h-10zM50 60L60 60L60 70ZM80 60L90 60L80 70ZM40 70L50 "
    "80L40 80ZM100 70L100 80L90 80ZM50 70h10v10h-10zM80 70h10v10h-10zM10 80h10v10h-10zM120 80h10v10h-10zM20 80L30 80L20 90ZM110 80L120 "
    "80L120 90ZM30 80h10v10h-10zM100 80h10v10h-10zM40 80h10v10h-10zM90 80h10v10h-10zM50 80L60 90L50 90ZM90 80L90 90L80 90ZM60 100h10v10"
    "h-10zM70 100h10v10h-10zM20 110L30 120L20 120ZM120 110L120 120L110 120Z";

// the way the mockup writes a cell, 10 units wide
std::string SvgPath(const std::vector<CrestCell>& cells)
{
    std::string path;
    for (const CrestCell& cell : cells)
    {
        int x = cell.Column * 10, y = cell.Row * 10;
        auto point = [](int px, int py) { return std::to_string(px) + " " + std::to_string(py); };
        if (!cell.Cut)
        {
            path += "M" + point(x, y) + "h10v10h-10z";
            continue;
        }
        const std::string corners[4] = {point(x, y), point(x + 10, y), point(x + 10, y + 10), point(x, y + 10)};
        std::string triangle;
        for (int i = 0; i < 4; i++)
        {
            if (i != (int)*cell.Cut)
                triangle += (triangle.empty() ? "M" : "L") + corners[i];
        }
        path += triangle + "Z";
    }
    return path;
}

}

TEST(CrestPattern, aSeedGivesTheMockupsShapes)
{
    CrestPattern gameCode = MakeCrest("IRAO");
    CHECK(SvgPath(gameCode.Strong) == GAME_CODE_STRONG);
    CHECK(SvgPath(gameCode.Faint) == GAME_CODE_FAINT);

    CrestPattern hash = MakeCrest("0123456789abcdef0123456789abcdef");
    CHECK(SvgPath(hash.Strong) == HASH_STRONG);
    CHECK(SvgPath(hash.Faint) == HASH_FAINT);
}

// The paths' starts, from the Kotlin rules run in Python: an accent is one unit, and an emoji counts by its first half only
TEST(CrestPattern, aSeedIsReadInUtf16Units)
{
    CrestPattern crest = MakeCrest("Pok\xC3\xA9mon \xF0\x9F\x98\x80");
    CHECK(SvgPath(crest.Strong).starts_with("M20 10h10v10h-10zM110 10h10v10h-10zM30 10L40 10L30 20ZM100 10L110 10L110 20ZM50 10h10v10h-10zM80 10h10v10h-10z"));
    CHECK(SvgPath(crest.Faint).starts_with("M40 0L50 0L40 10ZM90 0L100 0L100 10ZM60 10h10v10h-10zM70 10h10v10h-10zM40 20L50 20L40 30ZM90 20L100 20L100 30Z"));
}

TEST(CrestPattern, edgesAreMirroredAndLeaveNoGap)
{
    std::array<int, CREST_SIZE + 1> tens = CrestEdges(140);
    for (int i = 0; i <= CREST_SIZE; i++)
        CHECK_EQ(i * 10, tens[i]);
    for (int side = 1; side <= 600; side++)
    {
        std::array<int, CREST_SIZE + 1> edges = CrestEdges(side);
        CHECK_EQ(0, edges.front());
        CHECK_EQ(side, edges.back());
        CHECK(std::is_sorted(edges.begin(), edges.end()));
        // an odd side has one pixel too many, which the middle takes
        for (int i = 0; i <= 6; i++)
            CHECK_EQ(side - edges[i], edges[CREST_SIZE - i]);
    }
}

TEST(CrestPattern, theHashIsTheSeedElseTheFileNameElseTheName)
{
    Frontend::LibraryEntry entry;
    entry.Title = "Game";
    CHECK(CrestSeed(entry) == "Game");
    entry.FileName = "game.nds";
    CHECK(CrestSeed(entry) == "game.nds");
    entry.RaHash = "abc";
    CHECK(CrestSeed(entry) == "abc");
}

}
