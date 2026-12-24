#include "PauseLayout.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "PosixCompat.h"

namespace Ui
{

namespace
{

constexpr float SIDE_BY_SIDE_MIN_WIDTH = 600;
// the space the two layouts were drawn for
constexpr float WIDE_WIDTH = 1280, WIDE_HEIGHT = 720;
constexpr float TALL_WIDTH = 412, TALL_HEIGHT = 915;
constexpr float MIN_SCALE = 0.5f, MAX_SCALE = 1.5f;
// how much more than the width the big pieces may grow in a tall window
constexpr float TALL_GROWTH = 1.35f;
// under WIDE_HEIGHT the title and gaps shrink, down to their smallest at this height
constexpr float LOW_HEIGHT = 480;
// the title's box is 12 of its font's pixels tall
constexpr float TITLE_BOX = 0.657f;

constexpr float BUTTON_HEIGHT = 60, MIN_BUTTON_HEIGHT = 44, MIN_RESUME_HEIGHT = 48;
constexpr float MIN_SLOT_HEIGHT = 110, MIN_SCROLLED_SLOT_HEIGHT = 100, MIN_PICTURE_HEIGHT = 37;
// a card's name line and paddings under its 4:3 picture
constexpr float SLOT_LABEL_HEIGHT = 40;
constexpr float SCROLL_PEEK = 24;
constexpr int QUICK_SLOTS = 4;

PauseLayout WideLayout(float width, float height)
{
    float across = std::clamp(width / WIDE_WIDTH, MIN_SCALE, MAX_SCALE);
    float scale = std::clamp(std::min(across * TALL_GROWTH, height / WIDE_HEIGHT), MIN_SCALE, MAX_SCALE);
    // the title gives way faster than the rest, as the rows under it can't get smaller than a finger
    float roominess = std::clamp((height - LOW_HEIGHT) / (WIDE_HEIGHT - LOW_HEIGHT), 0.f, 1.f);
    float growth = std::min({across * TALL_GROWTH, std::max(height / WIDE_HEIGHT, 1.f), MAX_SCALE});
    PauseLayout layout {};
    layout.SideBySide = true;
    layout.FrameExtent = 480 * across;
    layout.TitleStart = 392 * across;
    layout.TitleTop = std::lerp(6.f, 34 * growth, roominess);
    layout.TitleSize = std::lerp(72.f, 168 * growth, roominess);
    layout.TitleOffset = layout.TitleSize / 14;
    layout.BodyStart = 530 * across;
    layout.BodyTop = layout.TitleTop + layout.TitleSize * TITLE_BOX + std::lerp(2.f, 5.6f * growth, roominess);
    layout.BodyEnd = 20;
    layout.Gap = std::lerp(8.f, 12.f, roominess);
    layout.ResumeOverlap = 110 * across;
    layout.ResumeHeight = 142 * scale;
    layout.ResumeSize = 132 * scale;
    layout.RowHeight = std::clamp(88 * scale, 88.f, 96.f);
    return layout;
}

PauseLayout TallLayout(float width, float height)
{
    float scale = std::clamp(std::min(width / TALL_WIDTH, height / TALL_HEIGHT), MIN_SCALE, MAX_SCALE);
    PauseLayout layout {};
    layout.FrameExtent = 236 * scale;
    layout.TitleStart = 7;
    layout.TitleTop = 189 * scale;
    layout.TitleSize = 134 * scale;
    layout.TitleOffset = 9 * scale;
    layout.BodyStart = layout.BodyEnd = 12;
    layout.BodyTop = 296 * scale;
    layout.Gap = 12;
    layout.ResumeHeight = 128 * scale;
    layout.ResumeSize = 108 * scale;
    layout.RowHeight = std::clamp(96 * scale, 64.f, 96.f);
    return layout;
}

float NaturalSlotHeight(float cardWidth)
{
    return cardWidth * 3 / 4 + SLOT_LABEL_HEIGHT;
}

float FittingSlotHeight(int rows, float room)
{
    return (room - SLOT_GAP * (rows - 1)) / rows;
}

float SlotCardHeight(float cardWidth, int rows, float room)
{
    return std::min(NaturalSlotHeight(cardWidth), std::max(FittingSlotHeight(rows, room), MIN_SLOT_HEIGHT));
}

}

const FrameStrip FRAME_STRIP[FRAME_STRIPS] = {
    {0, 0.18f, -14 / 480.f}, {0.18f, 0.41f, 22 / 480.f}, {0.41f, 0.5f, -34 / 480.f},
    {0.5f, 0.72f, 14 / 480.f}, {0.72f, 0.88f, -25 / 480.f}, {0.88f, 1, 8 / 480.f},
};

PauseLayout MakePauseLayout(float width, float height)
{
    return width >= SIDE_BY_SIDE_MIN_WIDTH && width >= height ? WideLayout(width, height) : TallLayout(width, height);
}

float GameTabHeights::AboveCards() const
{
    float height = Resume + 2 * Gap + ButtonGap * std::max((int)Buttons.size() - 1, 0);
    for (float button : Buttons)
        height += button;
    return height;
}

GameTabHeights FitGameTab(float room, float resume, int buttonRows, float cardWidth, float label, float nameLabel)
{
    auto heightsAt = [&](float share, float cardLabel, bool showsDates)
    {
        GameTabHeights heights;
        heights.Resume = std::lerp(std::min(MIN_RESUME_HEIGHT, resume), resume, share);
        heights.Gap = std::lerp(8.f, PAUSE_GAP, share);
        heights.ButtonGap = std::lerp(6.f, PAUSE_BUTTON_GAP, share);
        heights.Buttons.assign(buttonRows, std::lerp(MIN_BUTTON_HEIGHT, BUTTON_HEIGHT, share));
        float card = cardLabel + MIN_PICTURE_HEIGHT;
        heights.Card = std::lerp(card, std::max(card, MIN_SLOT_HEIGHT), share);
        heights.ShowsDates = showsDates;
        return heights;
    };
    GameTabHeights low = heightsAt(0, label, true);
    bool showsDates = low.AboveCards() + low.Card <= room;
    if (!showsDates)
        low = heightsAt(0, nameLabel, false);
    float lowest = low.AboveCards() + low.Card;
    float cardLabel = showsDates ? label : nameLabel;
    GameTabHeights full = heightsAt(1, cardLabel, showsDates);
    float share = std::clamp((room - lowest) / (full.AboveCards() + full.Card - lowest), 0.f, 1.f);
    if (share >= 1)
        full.Card = std::max(full.Card, SlotCardHeight(cardWidth, 1, room - full.AboveCards()));
    if (share >= 1 || lowest <= room)
        return share >= 1 ? full : heightsAt(share, cardLabel, showsDates);
    // they scroll, so the names have room again and the edge cuts through the pictures
    low = heightsAt(0, label, true);
    low.Card = std::max(MIN_SLOT_HEIGHT, room - low.AboveCards() + label);
    return low;
}

GameTabHeights StackedGameTab(float room, float resume, int buttonRows, float cardWidth, int cardRows)
{
    GameTabHeights heights;
    heights.Resume = resume;
    heights.Gap = PAUSE_GAP;
    heights.ButtonGap = PAUSE_BUTTON_GAP;
    heights.Buttons.assign(buttonRows, BUTTON_HEIGHT);
    heights.Card = SlotCardHeight(cardWidth, cardRows, room - heights.AboveCards());
    return heights;
}

std::vector<int> ActionRows(int count, bool isWide)
{
    if (isWide && count == 5)
        return {3, 2};
    std::vector<int> rows(count / 2, 2);
    if (count % 2)
        rows.push_back(1);
    return rows;
}

float FitMenuRow(float full, float room)
{
    return std::clamp((room - 2) / 4, 56.f, full);
}

int SlotColumns(float width)
{
    return width >= 560 ? 4 : width >= 400 ? 3 : 2;
}

int QuickSlotColumns(float width, bool isSideBySide)
{
    // beside the frame a card needs the width of its name, under it the width of a finger or two
    return width >= (isSideBySide ? 320 : 400) ? QUICK_SLOTS : QUICK_SLOTS / 2;
}

float SlotGridCardHeight(float cardWidth, int rows, float room)
{
    if (FittingSlotHeight(rows, room) >= MIN_SLOT_HEIGHT)
        return SlotCardHeight(cardWidth, rows, room);
    int whole = std::clamp((int)((room - SCROLL_PEEK) / (MIN_SCROLLED_SLOT_HEIGHT + SLOT_GAP)), 1, rows);
    float height = (room - SCROLL_PEEK) / whole - SLOT_GAP;
    return std::min(NaturalSlotHeight(cardWidth), std::max(height, MIN_SCROLLED_SLOT_HEIGHT));
}

std::string SlotDate(time_t when, time_t now, bool isBrief)
{
    tm then {}, today {};
    if (localtime_s(&then, &when) != 0 || localtime_s(&today, &now) != 0)
        return "";
    int hour = then.tm_hour % 12;
    char date[32], clock[32];
    snprintf(date, sizeof(date), "%d/%d", then.tm_mon + 1, then.tm_mday);
    snprintf(clock, sizeof(clock), "%d:%02d %s", hour ? hour : 12, then.tm_min, then.tm_hour < 12 ? "AM" : "PM");
    if (!isBrief)
        return std::string(date) + " " + clock;
    return then.tm_year == today.tm_year && then.tm_yday == today.tm_yday ? clock : date;
}

std::vector<FrameBox> ScreenBoxes(float width, float height, bool isStacked, float gap)
{
    if (width <= gap || height <= gap)
        return {};
    if (isStacked)
    {
        float each = std::floor((height - gap) / 2);
        return {{ImVec2(0, 0), ImVec2(width, each)}, {ImVec2(0, each + gap), ImVec2(width, 2 * each + gap)}};
    }
    if (width < height * 2.4f)
        return {{ImVec2(0, 0), ImVec2(width, height)}};
    float each = std::floor((width - gap) / 2);
    return {{ImVec2(0, 0), ImVec2(each, height)}, {ImVec2(each + gap, 0), ImVec2(2 * each + gap, height)}};
}

FrameBox CropToShape(ImVec2 size, ImVec2 box)
{
    float scale = std::max(box.x / size.x, box.y / size.y);
    float x = box.x / scale / size.x / 2, y = box.y / scale / size.y / 2;
    return {ImVec2(0.5f - x, 0.5f - y), ImVec2(0.5f + x, 0.5f + y)};
}

InkPair MakeInkPair(ImU32 black, ImU32 white)
{
    auto channel = [](ImU32 color, int index) { return (float)(color >> (8 * index) & 0xFF); };
    auto pack = [](const float (&rgb)[3], float alpha)
    {
        auto byte = [](float value) { return (int)std::clamp(value + 0.5f, 0.f, 255.f); };
        return IM_COL32(byte(rgb[0]), byte(rgb[1]), byte(rgb[2]), byte(alpha));
    };
    // the least wash whose own color can still give every channel of [black]
    float wash = std::max({channel(black, 0), channel(black, 1), channel(black, 2)}), rest = 255 - wash;
    if (wash <= 0 || rest <= 0)
        return {white, rest <= 0 ? black : 0};
    float tint[3], over[3];
    for (int i = 0; i < 3; i++)
    {
        tint[i] = (channel(white, i) - channel(black, i)) / rest * 255;
        over[i] = channel(black, i) / wash * 255;
    }
    return {pack(tint, 255), pack(over, wash)};
}

}
