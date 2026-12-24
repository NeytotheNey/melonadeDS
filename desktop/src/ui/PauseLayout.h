// The pause menu's sizes and places in reference pixels, as the app's PauseMenuLayout.kt has them; plain math, tested without ImGui.
#pragma once

#include <ctime>
#include <string>
#include <vector>

#include "imgui.h"

namespace Ui
{

constexpr float PAUSE_GAP = 10; // between Resume, the buttons and the quick slots
constexpr float PAUSE_BUTTON_GAP = 8;
constexpr float SLOT_GAP = 8;
constexpr float SLOT_PADDING = 5;

struct PauseLayout
{
    // the frame is beside the menu, not on top of it
    bool SideBySide;
    // the frame's width beside the menu, or its height on top of it
    float FrameExtent;
    float TitleStart, TitleTop, TitleSize, TitleOffset;
    float BodyStart, BodyTop, BodyEnd;
    // between the header, the tabs, the open tab and the hints
    float Gap;
    // how far Resume reaches over the frame
    float ResumeOverlap;
    float ResumeHeight, ResumeSize;
    float RowHeight;
};
PauseLayout MakePauseLayout(float width, float height);

// the Game tab's heights, with one of [Buttons] for each row of them
struct GameTabHeights
{
    float Resume = 0, Gap = 0, ButtonGap = 0, Card = 0;
    std::vector<float> Buttons;
    // without room the cards have only the slots' names
    bool ShowsDates = true;
    float AboveCards() const;
};
// Everything as drawn when [room] has the height, else all shrinks alike; [label] is a card's name and date's height, [nameLabel] the name's alone.
GameTabHeights FitGameTab(float room, float resume, int buttonRows, float cardWidth, float label, float nameLabel);
// the Game tab under the frame: only the cards give way, in [cardRows] rows
GameTabHeights StackedGameTab(float room, float resume, int buttonRows, float cardWidth, int cardRows);

// how many buttons go in each row: two, or three in the first of two rows when five have the room for it
std::vector<int> ActionRows(int count, bool isWide);
// a Tools or System row's height, so that four fit in [room]
float FitMenuRow(float full, float room);

int SlotColumns(float width);
int QuickSlotColumns(float width, bool isSideBySide);
// a slot card's height so that [rows] fill [room]; when they don't fit, the last one in view shows that more follow
float SlotGridCardHeight(float cardWidth, int rows, float room);

// a card's date: "12/24 2:03 PM", or [isBrief] only the time of a save from today and only the date of an older one
std::string SlotDate(time_t when, time_t now, bool isBrief);

// a strip of a screen, from [Top] to [Bottom] of its height, moved [Shift] of its width to the right
struct FrameStrip
{
    float Top, Bottom, Shift;
};
constexpr int FRAME_STRIPS = 6;
extern const FrameStrip FRAME_STRIP[FRAME_STRIPS];

struct FrameBox
{
    ImVec2 Min, Max;
};
// where the two screens go in [width] x [height]: both under each other when [isStacked], else side by side in a wide area or the top one alone
std::vector<FrameBox> ScreenBoxes(float width, float height, bool isStacked, float gap);
// the middle of a picture [size] large in the shape of [box], as texture coordinates
FrameBox CropToShape(ImVec2 size, ImVec2 box);

// Two inks for a picture without a shader: drawn times [Tint], then a [Wash] over it, black comes out as one and white as the other.
struct InkPair
{
    ImU32 Tint, Wash;
};
InkPair MakeInkPair(ImU32 black, ImU32 white);

}
