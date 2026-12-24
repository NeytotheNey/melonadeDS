// The launch card's places (the app's LaunchCardLayoutTest.kt) and its times
#include "Test.h"

#include <cmath>

#include "ui/LaunchCardLayout.h"

using namespace Ui;

namespace
{

constexpr int WIDTH = 1280, HEIGHT = 720;
constexpr LaunchRect CARD {460, 180, 820, 540};
constexpr LaunchRect TOP_HALF {460, 180, 820, 360}, BOTTOM_HALF {460, 360, 820, 540};
constexpr LaunchArea LEFT {LaunchDisplay::Main, {20, 112, 632, 571}}, RIGHT {LaunchDisplay::Main, {648, 112, 1260, 571}};
constexpr LaunchArea SECOND {LaunchDisplay::Second, {0, 0, 1280, 720}};
using Areas = std::vector<LaunchArea>;
using Pieces = std::vector<LaunchPiece>;

Pieces PiecesAt(float progress, const Areas& areas, LaunchDisplay display = LaunchDisplay::Main)
{
    return LaunchPieces(progress, display, WIDTH, HEIGHT, areas, 24);
}

bool IsNear(float a, float b)
{
    return std::abs(a - b) < 0.001f;
}

}

TEST(LaunchCard, staysClosedUntilTheScreensAreKnown)
{
    Pieces closed {{LaunchPart::Whole, CARD}};
    CHECK(PiecesAt(0, {LEFT, RIGHT}) == closed);
    CHECK(PiecesAt(0.6f, {}) == closed);
    CHECK(PiecesAt(0.6f, {}, LaunchDisplay::Second).empty());
}

TEST(LaunchCard, theHalvesGoTheDrawnWay)
{
    Areas areas {LEFT, RIGHT};
    CHECK((PiecesAt(0.2f, areas) == Pieces {{LaunchPart::Top, {436, 180, 796, 360}}, {LaunchPart::Bottom, {484, 360, 844, 540}}}));
    CHECK((PiecesAt(0.42f, areas) == Pieces {{LaunchPart::Top, {146, 180, 506, 360}}, {LaunchPart::Bottom, {774, 360, 1134, 540}}}));
    CHECK((PiecesAt(LAUNCH_OPEN_END, areas) == Pieces {{LaunchPart::Top, LEFT.Rect}, {LaunchPart::Bottom, RIGHT.Rect}}));
    CHECK(PiecesAt(1, areas) == PiecesAt(LAUNCH_OPEN_END, areas));
}

TEST(LaunchCard, screensUnderEachOtherPullTheHalvesUpAndDown)
{
    Pieces moved = PiecesAt(0.42f, {{LaunchDisplay::Main, {400, 0, 880, 360}}, {LaunchDisplay::Main, {400, 360, 880, 720}}});
    CHECK(moved[0].Rect.Left == CARD.Left && moved[1].Rect.Left == CARD.Left);
    CHECK(moved[0].Rect.CenterY() == 180 && moved[1].Rect.CenterY() == 540);
}

TEST(LaunchCard, swappedScreensCrossNothing)
{
    Pieces moved = PiecesAt(0.2f, {RIGHT, LEFT});
    CHECK(moved[0].Part == LaunchPart::Top && moved[0].Rect.Left == 484);
}

TEST(LaunchCard, oneScreenGetsTheWholeCard)
{
    LaunchArea area {LaunchDisplay::Main, {100, 0, 1180, 720}};
    CHECK((PiecesAt(LAUNCH_OPEN_END, {area}) == Pieces {{LaunchPart::Whole, area.Rect}}));
    CHECK(PiecesAt(0.5f, {area}, LaunchDisplay::Second).empty());
}

TEST(LaunchCard, eachWindowGrowsItsOwnHalfInPlace)
{
    Areas areas {LEFT, SECOND};
    for (float progress : {0.18f, 0.2f, 0.3f, 0.42f})
    {
        CHECK((PiecesAt(progress, areas) == Pieces {{LaunchPart::Top, TOP_HALF}}));
        CHECK((PiecesAt(progress, areas, LaunchDisplay::Second) == Pieces {{LaunchPart::Bottom, BOTTOM_HALF}}));
    }
    CHECK(PiecesAt(1, areas, LaunchDisplay::Second)[0].Rect == SECOND.Rect);
}

TEST(LaunchCard, closesWhereTheGameShows)
{
    Areas expected {LEFT, RIGHT}, swapped {RIGHT, LEFT}, nearby {{LaunchDisplay::Main, LEFT.Rect.Moved(3, -2)}, RIGHT};
    CHECK(LaunchClosingAreas(expected, {}, true) == expected);
    CHECK(LaunchClosingAreas(expected, nearby, true) == nearby);
    CHECK(LaunchClosingAreas(expected, swapped, false) == swapped);
    CHECK(LaunchClosingAreas({}, expected, false) == expected);
}

TEST(LaunchCard, isCutWhenItOpenedTowardOtherPlaces)
{
    Areas expected {LEFT, RIGHT};
    CHECK(LaunchClosingAreas(expected, {RIGHT, LEFT}, true).empty());
    CHECK(LaunchClosingAreas(expected, {LEFT}, true).empty());
    CHECK(LaunchClosingAreas(expected, {LEFT, SECOND}, true).empty());
    CHECK(LaunchClosingAreas({}, {}, false).empty());
}

TEST(LaunchCard, theHalvesShareOneCrestAtTheHinge)
{
    CHECK(LaunchCrestSide(WIDTH, HEIGHT) == 320);
    int left = 0, top = 0;
    for (const LaunchPiece& piece : Pieces {{LaunchPart::Whole, CARD}, {LaunchPart::Top, TOP_HALF}, {LaunchPart::Bottom, BOTTOM_HALF}})
    {
        LaunchCrestOffset(piece, 320, left, top);
        CHECK(left == 480 && top == 200);
    }
    // an odd side, whose halves still meet
    int bottomTop = 0;
    LaunchCrestOffset({LaunchPart::Top, TOP_HALF}, 321, left, top);
    LaunchCrestOffset({LaunchPart::Bottom, BOTTOM_HALF}, 321, left, bottomTop);
    CHECK(top == bottomTop);
}

TEST(LaunchCard, piecesCloseOnlyOnceTheyAreInPlace)
{
    CHECK(LaunchClosedShare(LAUNCH_OPEN_END) == 0 && LaunchClosedShare(1) == 1);
}

TEST(LaunchCard, holdsUntilItKnowsWhereToAndOpensInItsTime)
{
    LaunchTimeline launch(1000);
    CHECK(launch.Progress(1000) == 0 && launch.Progress(5000) == LAUNCH_HOLD_END);
    launch.SetAreas(1060, {});
    CHECK(launch.Progress(5000) == LAUNCH_HOLD_END);
    launch.SetAreas(1060, {LEFT, RIGHT});
    // known early, it still holds its whole 162 ms
    CHECK(IsNear(launch.Progress(1162), LAUNCH_HOLD_END) && IsNear(launch.Progress(1162 + 216), 0.42f));
    CHECK(launch.Progress(1162 + 468) >= 0.6999f && launch.Progress(9000) == LAUNCH_OPEN_END);
    CHECK(!launch.IsOver(9000));
}

TEST(LaunchCard, theTargetStaysOnceTheCardOpened)
{
    LaunchTimeline launch(0);
    launch.SetAreas(60, {LEFT, RIGHT});
    launch.SetAreas(150, {RIGHT, LEFT});
    CHECK((launch.Areas() == Areas {RIGHT, LEFT}));
    launch.SetAreas(200, {LEFT, RIGHT});
    CHECK((launch.Areas() == Areas {RIGHT, LEFT}));
    // the screens did move meanwhile, so it's cut
    launch.OnFirstFrame(210, {LEFT, RIGHT});
    CHECK(launch.Areas().empty() && launch.IsOver(210));
}

TEST(LaunchCard, aLongLoadDoesntSkipTheOpening)
{
    LaunchTimeline launch(0);
    launch.SetAreas(3000, {LEFT, RIGHT});
    CHECK(IsNear(launch.Progress(3000), LAUNCH_HOLD_END) && IsNear(launch.Progress(3090), 0.28f));
}

TEST(LaunchCard, goesTheRestOfItsWayInAQuarterSecondAtMost)
{
    LaunchTimeline quick(0);
    quick.SetAreas(60, {LEFT, RIGHT});
    quick.OnFirstFrame(90, {LEFT, RIGHT});
    CHECK(IsNear(quick.Progress(90), 0.1f) && IsNear(quick.Progress(215), 0.55f));
    CHECK(!quick.IsOver(339) && quick.IsOver(340) && quick.Progress(340) == 1);
    // further frames change nothing
    quick.OnFirstFrame(300, {RIGHT, LEFT});
    CHECK(quick.IsOver(340));

    LaunchTimeline open(0);
    open.SetAreas(0, {LEFT, RIGHT});
    open.OnFirstFrame(5000, {LEFT, RIGHT});
    CHECK(!open.IsOver(5249) && open.IsOver(5251));
}

TEST(LaunchCard, givesUpWaitingForAFrameAndIsCutForOtherPlaces)
{
    LaunchTimeline waiting(0);
    waiting.SetAreas(60, {LEFT, RIGHT});
    waiting.SetRunning(60);
    CHECK(!waiting.IsOver(3059) && waiting.IsOver(3060));

    LaunchTimeline moved(0);
    moved.SetAreas(0, {LEFT, RIGHT});
    moved.OnFirstFrame(700, {LEFT});
    CHECK(moved.IsOver(700));
}
