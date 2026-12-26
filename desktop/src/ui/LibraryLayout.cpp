#include "LibraryLayout.h"

#include <algorithm>
#include <cmath>

namespace Ui
{

namespace
{

constexpr float MIN_WIDE_WIDTH = 480;
constexpr float LOW_HEIGHT = 560;
constexpr float LOW_SIDE_HEIGHT = 544;
// narrower than this, the name's letters no longer read as a name
constexpr float MIN_NAME_WIDTH = 56;
// Jersey 10's capitals are 10 of its font pixels tall, and its em 1400 / 75 of them
constexpr float CAPITAL_FONT_PIXELS = 10;
constexpr float EM_FONT_PIXELS = 1400.f / 75.f;
// how much more than capitals the pixel font's letters may reach above and below, as a Q's tail does
constexpr float TAIL_SHARE = 0.12f;

float FittingName(float wanted, float room)
{
    float width = std::min(wanted, room);
    return width >= MIN_NAME_WIDTH ? width : 0;
}

}

bool IsWideWindow(float width, float height)
{
    return width > height && width >= MIN_WIDE_WIDTH;
}

bool IsLowWindow(float width, float height)
{
    return IsWideWindow(width, height) && height < LOW_HEIGHT;
}

LibrarySizes MakeLibrarySizes(float width, float height)
{
    if (IsWideWindow(width, height))
    {
        // a narrow panel limits PLAY's word, so more height would only be empty
        float side = std::clamp(width * 0.297f, 232.f, 380.f), play = std::min(height * 0.239f, side * 0.5f);
        return {true, height < LOW_SIDE_HEIGHT, side, height >= LOW_HEIGHT ? 102.f : 64.f, 0, std::clamp(play, 80.f, 172.f), 20};
    }
    return {false, false, 0, height >= 700 ? 74.f : 56.f, std::clamp(height * 0.257f, 128.f, 235.f), std::clamp(height * 0.122f, 76.f, 112.f), 12};
}

float NameColumnWidth(bool isWide, float width, float height)
{
    float letters = isWide ? std::min(width * 0.169f, height * 0.26f) : std::min(width * 0.265f, height * 0.234f);
    return letters + LIBRARY_NAME_GAP;
}

ControlPlan PlanControls(float width, float wantedName, float margin, float wantedRow, bool isLow)
{
    float name = FittingName(wantedName, isLow ? wantedName : width - LIBRARY_BUTTONS_WIDTH);
    float room = std::max(width - (isLow ? margin : std::max(name, margin)), 0.f);
    return {name, wantedRow > 0 ? std::min(wantedRow, room) : room};
}

int StripPlaces::First(float scroll) const
{
    int index = std::clamp((int)(scroll / Chip) - 1, 0, std::max(Count - 1, 0));
    while (index + 1 < Count && Left(index) + Width(index) <= scroll)
        index++;
    return index;
}

StripPlaces MakeStripPlaces(float width, int count, int selected, bool isWide, float minChip, float maxChip, float tallChip, float growth)
{
    return {isWide ? std::clamp((width - growth) / std::max(count, 1), minChip, maxChip) : tallChip, growth, count, selected};
}

float ScrollToWhole(float scroll, float offset, float size, float room, float total, float margin)
{
    scroll = std::max(scroll, offset + size + margin - room);
    scroll = std::min(scroll, offset - margin);
    return std::clamp(scroll, 0.f, std::max(total - room, 0.f));
}

int FittingCount(const std::vector<float>& heights, float gap, float room)
{
    float used = 0;
    for (size_t i = 0; i < heights.size(); i++)
    {
        used += heights[i] + (i > 0 ? gap : 0);
        if (used > room)
            return (int)i;
    }
    return (int)heights.size();
}

float WordFit::LeftShift(float inkTop) const
{
    return IsPixelFont ? 0 : std::max(inkTop * Em - Baseline, 0.f);
}

WordFit FitWord(float room, float inkTop, float inkBottom)
{
    float capitals = CAPITAL_FONT_PIXELS / EM_FONT_PIXELS;
    if (inkTop + inkBottom <= capitals * (1 + 2 * TAIL_SHARE))
    {
        float fontPixel = std::max(std::floor(room / CAPITAL_FONT_PIXELS), 1.f);
        return {fontPixel * EM_FONT_PIXELS, CAPITAL_FONT_PIXELS * fontPixel, true};
    }
    float em = room / (inkTop + inkBottom);
    return {em, inkTop * em, false};
}

}
