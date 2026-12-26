// The sizes and places of the library's parts, as in the app (LibraryLayout.kt, GameStrip.kt); reference pixels, tested without ImGui.
#pragma once

#include <vector>

namespace Ui
{

// a button and the search field
constexpr float LIBRARY_CONTROL = 44;
constexpr float LIBRARY_CONTROL_GAP = 6;
// the four buttons as squares
constexpr float LIBRARY_BUTTONS_WIDTH = LIBRARY_CONTROL * 4 + LIBRARY_CONTROL_GAP * 3;
// what the moving name's column has beside its letters
constexpr float LIBRARY_NAME_GAP = 18;

// the details go beside the games in a wide window, else below them
bool IsWideWindow(float width, float height);
// a window as low as a phone held sideways, whose buttons lie over the name's column
bool IsLowWindow(float width, float height);

struct LibrarySizes
{
    bool IsWide = false;
    bool HasLowSide = false; // the panel beside the games has a smaller title and fewer facts
    float Side = 0, Strip = 0, Info = 0, Play = 0, Margin = 0;
};
LibrarySizes MakeLibrarySizes(float width, float height);

// the moving name's column beside a picture of [width] x [height]
float NameColumnWidth(bool isWide, float width, float height);

// how wide the name's column and the buttons are; the buttons come first, so the name gets narrower or goes
struct ControlPlan
{
    float Name = 0, Row = 0;
};
// [width] is from the window's edge to the end of the buttons, which take [wantedRow] of it (or all with 0) and at least [margin] off
ControlPlan PlanControls(float width, float wantedName, float margin, float wantedRow, bool isLow);

// The games' chips in a row, of which the selected one is [Growth] wider.
struct StripPlaces
{
    float Chip = 0, Growth = 0;
    int Count = 0, Selected = -1;

    float Left(int index) const { return Chip * index + (Selected >= 0 && index > Selected ? Growth : 0); }
    float Width(int index) const { return index == Selected ? Chip + Growth : Chip; }
    float Total() const { return Count > 0 ? Left(Count - 1) + Width(Count - 1) : 0; }
    // the first chip in sight at [scroll]; the ones after it are drawn until one starts past the room
    int First(float scroll) const;
};
// [width] and the chips' sizes in the same unit; a short library's chips fill the width
StripPlaces MakeStripPlaces(float width, int count, int selected, bool isWide, float minChip, float maxChip, float tallChip, float growth);

// the scroll nearest [scroll] that shows [size] at [offset] whole, with [margin] around it, in [room] of [total]
float ScrollToWhole(float scroll, float offset, float size, float room, float total, float margin);

// how many of the first [heights] fit into [room] with [gap] between them
int FittingCount(const std::vector<float>& heights, float gap, float room);

// A name's letters in a column: the size of their em and how far their baseline is from where their tops may reach, in device pixels.
struct WordFit
{
    float Em = 0, Baseline = 0;
    bool IsPixelFont = false;

    // how far the letters stand off the window's edge, for what reaches [inkTop] of an em above the baseline
    float LeftShift(float inkTop) const;
};
// letters that reach [inkTop] above and [inkBottom] below the baseline (shares of an em), in [room] device pixels
WordFit FitWord(float room, float inkTop, float inkBottom);

}
