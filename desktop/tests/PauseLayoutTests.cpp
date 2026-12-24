// The pause menu's sizes and places (the wide and tall numbers are the app's PauseMenuLayout.kt's)
#include "Test.h"

#include <cmath>
#include <ctime>

#include "ui/PauseLayout.h"

using namespace Ui;

namespace
{

bool IsNear(float a, float b, float slack = 0.01f)
{
    return std::abs(a - b) <= slack;
}

int Channel(ImU32 color, int index)
{
    return color >> (8 * index) & 0xFF;
}

// what a channel of a picture comes out as with [inks] drawn over it
float Inked(InkPair inks, float value, int index)
{
    float wash = Channel(inks.Wash, 3) / 255.f;
    return value * Channel(inks.Tint, index) * (1 - wash) + Channel(inks.Wash, index) * wash;
}

time_t LocalTime(int year, int month, int day, int hour, int minute)
{
    tm local {};
    local.tm_year = year - 1900;
    local.tm_mon = month - 1;
    local.tm_mday = day;
    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_isdst = -1;
    return mktime(&local);
}

}

TEST(PauseLayout, theFrameIsBesideTheMenuOnlyInAWideWindow)
{
    PauseLayout wide = MakePauseLayout(1280, 720);
    CHECK(wide.SideBySide);
    CHECK(IsNear(wide.FrameExtent, 480) && IsNear(wide.TitleStart, 392) && IsNear(wide.TitleTop, 34));
    CHECK(IsNear(wide.TitleSize, 168) && IsNear(wide.TitleOffset, 12));
    CHECK(IsNear(wide.BodyStart, 530) && IsNear(wide.BodyTop, 150, 0.1f) && IsNear(wide.ResumeHeight, 142));
    CHECK(!MakePauseLayout(480, 760).SideBySide);
    CHECK(!MakePauseLayout(599, 400).SideBySide);
    CHECK(!MakePauseLayout(800, 1000).SideBySide);
    PauseLayout tall = MakePauseLayout(412, 915);
    CHECK(IsNear(tall.FrameExtent, 236) && IsNear(tall.BodyTop, 296) && tall.ResumeOverlap == 0);
}

TEST(PauseLayout, aLowWindowKeepsRoomForTheRows)
{
    PauseLayout low = MakePauseLayout(960, 480);
    CHECK(low.SideBySide && IsNear(low.TitleSize, 72) && IsNear(low.Gap, 8));
    CHECK(low.BodyTop < 60);
}

TEST(PauseLayout, theGameTabShrinksToItsRoom)
{
    for (float room = 270; room <= 900; room += 7)
    {
        GameTabHeights heights = FitGameTab(room, 142, 2, 176, 37, 37);
        CHECK(heights.AboveCards() + heights.Card <= room + 0.01f);
        CHECK(heights.Resume >= 48 && heights.Resume <= 142 && heights.Buttons[0] >= 44);
    }
    GameTabHeights full = FitGameTab(900, 142, 2, 176, 37, 37);
    CHECK(IsNear(full.Resume, 142) && IsNear(full.Buttons[0], 60) && IsNear(full.Card, 172));
}

TEST(PauseLayout, theDatesGoBeforeTheQuickSlotsScroll)
{
    // at the least, Resume, two rows of buttons, the gaps and a picture take 195
    CHECK(FitGameTab(240, 142, 2, 176, 40, 20).ShowsDates);
    GameTabHeights tight = FitGameTab(225, 142, 2, 176, 40, 20);
    CHECK(!tight.ShowsDates && tight.AboveCards() + tight.Card <= 225.01f);
    // when even the names don't fit, the cards are whole again and scroll
    GameTabHeights scrolled = FitGameTab(200, 142, 2, 176, 40, 20);
    CHECK(scrolled.ShowsDates && scrolled.Card >= 110);
}

TEST(PauseLayout, buttonsComeInRowsOfTwoOrThree)
{
    CHECK((ActionRows(4, true) == std::vector<int> {2, 2}));
    CHECK((ActionRows(5, true) == std::vector<int> {3, 2}));
    CHECK((ActionRows(5, false) == std::vector<int> {2, 2, 1}));
    CHECK((ActionRows(3, true) == std::vector<int> {2, 1}));
}

TEST(PauseLayout, slotCardsFillTheirRoomAndShowThatMoreFollow)
{
    CHECK(IsNear(SlotGridCardHeight(176, 3, 700), 172));
    CHECK(IsNear(SlotGridCardHeight(300, 3, 400), 128));
    float height = SlotGridCardHeight(220, 5, 300);
    int whole = (int)(300 / (height + SLOT_GAP));
    CHECK(height >= 100 && whole >= 1 && 300 - whole * (height + SLOT_GAP) >= 20);
}

TEST(PauseLayout, slotDatesAreShort)
{
    time_t now = LocalTime(2026, 12, 24, 23, 30);
    CHECK(SlotDate(LocalTime(2026, 12, 24, 14, 3), now, false) == "12/24 2:03 PM");
    CHECK(SlotDate(LocalTime(2026, 12, 24, 0, 5), now, true) == "12:05 AM");
    CHECK(SlotDate(LocalTime(2026, 11, 2, 9, 0), now, true) == "11/2");
    CHECK(SlotDate(LocalTime(2025, 12, 24, 9, 0), now, true) == "12/24");
}

TEST(PauseLayout, theStripsCoverTheScreen)
{
    float at = 0;
    for (const FrameStrip& strip : FRAME_STRIP)
    {
        CHECK(strip.Top == at && strip.Bottom > strip.Top);
        at = strip.Bottom;
    }
    CHECK(at == 1);
}

TEST(PauseLayout, screensAreStackedOrSideBySideOrAlone)
{
    std::vector<FrameBox> stacked = ScreenBoxes(480, 720, true, 8);
    CHECK(stacked.size() == 2 && stacked[0].Max.y == 356 && stacked[1].Min.y == 364 && stacked[1].Max.y == 720);
    CHECK(ScreenBoxes(480, 236, false, 8).size() == 1);
    CHECK(ScreenBoxes(700, 236, false, 8).size() == 2);
    CHECK(ScreenBoxes(4, 4, true, 8).empty());
}

TEST(PauseLayout, aCropKeepsTheScreensShape)
{
    FrameBox tall = CropToShape(ImVec2(256, 192), ImVec2(480, 480));
    CHECK(IsNear(tall.Min.y, 0) && IsNear(tall.Max.y, 1) && IsNear(tall.Max.x - tall.Min.x, 0.75f));
    FrameBox wide = CropToShape(ImVec2(256, 192), ImVec2(512, 192));
    CHECK(IsNear(wide.Min.x, 0) && IsNear(wide.Max.y - wide.Min.y, 0.5f) && IsNear(wide.Min.y, 0.25f));
}

TEST(PauseLayout, blackAndWhiteComeOutAsTheTwoInks)
{
    // the dark theme's ground to half melon, and the light one's half ink to melon, orange and pink
    ImU32 inks[][2] = {{IM_COL32(0, 0, 0, 255), IM_COL32(100, 128, 23, 255)}, {IM_COL32(105, 133, 28, 255), IM_COL32(200, 255, 46, 255)},
        {IM_COL32(133, 86, 31, 255), IM_COL32(255, 161, 51, 255)}, {IM_COL32(133, 51, 72, 255), IM_COL32(255, 92, 134, 255)}};
    for (auto& [black, white] : inks)
    {
        InkPair pair = MakeInkPair(black, white);
        for (int i = 0; i < 3; i++)
        {
            CHECK(IsNear(Inked(pair, 0, i), (float)Channel(black, i), 1.5f));
            CHECK(IsNear(Inked(pair, 1, i), (float)Channel(white, i), 1.5f));
        }
    }
}
