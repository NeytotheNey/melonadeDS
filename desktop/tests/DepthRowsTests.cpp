// Precise depth's rows (GPU3D_DepthRows.h), which keep trees side by side in one draw order
#include "GPU3D_DepthRows.h"
#include "Test.h"

namespace Tests
{

using namespace melonDS;

struct Corner
{
    s32 Y, Z, W;
};

static s32 PreciseDepthOf(const Corner& corner)
{
    return (s32)((s64)corner.Z * 0x800000 / corner.W) + 0x7FFE00;
}

static s32 Take(DepthRows& rows, const Corner& corner)
{
    return rows.Take(corner.Y, PreciseDepthOf(corner));
}

// two trees of one row in HeartGold at two camera positions, where rounding puts first the one and then the other in front
TEST(DepthRows, treesSideBySideTie)
{
    const Corner trees[][2] = {
        {{-2315669, 1572786, 2315669}, {-2315669, 1572785, 2315669}},
        {{-2322214, 1581199, 2322214}, {-2322214, 1581200, 2322214}},
    };
    CHECK_EQ(-4, PreciseDepthOf(trees[0][1]) - PreciseDepthOf(trees[0][0]));
    CHECK_EQ(4, PreciseDepthOf(trees[1][1]) - PreciseDepthOf(trees[1][0]));
    for (const auto& pair : trees)
    {
        DepthRows rows;
        CHECK_EQ(PreciseDepthOf(pair[0]), Take(rows, pair[0]));
        CHECK_EQ(PreciseDepthOf(pair[0]), Take(rows, pair[1]));
    }
}

TEST(DepthRows, rowsTieAcrossTheCells)
{
    DepthRows rows;
    CHECK_EQ(1, rows.Take(63, 1));
    CHECK_EQ(1, rows.Take(64, 2));
    CHECK_EQ(3, rows.Take(-64, 3));
    CHECK_EQ(3, rows.Take(-65, 4));
    CHECK_EQ(255, rows.Take(5000, 255));
    CHECK_EQ(255, rows.Take(5000, 256));
}

// a later row close by doesn't change what a vertex gets
TEST(DepthRows, theFirstRowWins)
{
    DepthRows rows;
    CHECK_EQ(1000, rows.Take(0, 1000));
    CHECK_EQ(1000, rows.Take(0, 1030));
    CHECK_EQ(1040, rows.Take(0, 1040));
    CHECK_EQ(1000, rows.Take(0, 1030));
}

// a decal less than one of the DS's 0x200 depth steps in front of what's under it, at the same height
TEST(DepthRows, decalsKeepTheirDepth)
{
    DepthRows rows;
    const Corner floor = {-1000000, 1572786, 2315669}, decal = {-1000000, 1572686, 2315569};
    const s32 lift = PreciseDepthOf(floor) - PreciseDepthOf(decal);
    CHECK(lift > 0 && lift < 0x200);
    CHECK_EQ(PreciseDepthOf(floor), Take(rows, floor));
    CHECK_EQ(PreciseDepthOf(decal), Take(rows, decal));
}

// without perspective one unit of Z is four of the DS's depth steps
TEST(DepthRows, flatLayersKeepTheirDepth)
{
    DepthRows rows;
    const Corner back = {100, 11, 4096}, front = {100, 10, 4096};
    CHECK_EQ(PreciseDepthOf(back), Take(rows, back));
    CHECK_EQ(PreciseDepthOf(front), Take(rows, front));
}

TEST(DepthRows, clearForgetsTheScene)
{
    DepthRows rows;
    CHECK_EQ(1, rows.Take(0, 1));
    rows.Clear();
    CHECK_EQ(2, rows.Take(0, 2));
}

// more rows than there is room for: the rest keep their own depth
TEST(DepthRows, fullTableKeepsDepths)
{
    DepthRows rows;
    for (int i = 0; i < 5000; i++)
        CHECK_EQ(i, rows.Take(i * 100, i));
    CHECK_EQ(0, rows.Take(0, 1));
    CHECK_EQ(5000, rows.Take(4999 * 100, 5000));
}

}
