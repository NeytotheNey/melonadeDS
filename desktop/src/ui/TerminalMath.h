// The Terminal look's plain math: the pixel font's sizes, cells, cut corners, motion; tested without ImGui.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "imgui.h"
#include "TerminalColors.h"

namespace Ui
{

// Jersey 10's capitals are 10 of its font pixels tall, small letters reach 2 below them, and wrapped lines are 17 apart
constexpr int BIG_CAPITAL_PIXELS = 10;
constexpr int BIG_DESCENDER_PIXELS = 2;
constexpr int BIG_LINE_PIXELS = 17;

// the device pixels one font pixel of Jersey 10 takes at the size nearest [emPx] that keeps them whole
int BigPixelsFor(float emPx);
// the font pixels a line of [text] is tall: its letters and one more above and below
int BigBoxPixels(const std::string& text);
// [wanted] device pixels per font pixel, or the most (at least 1) at which the line, [widthAt] that many, is no wider than [room]
int FitBigPixels(int wanted, float room, const std::function<float(int pixels)>& widthAt);

// the most whole pixels up to [size] at which a text, [widthAt] that size, is no wider than [room], at least 1
int FitTextPixels(int size, float room, const std::function<float(int size)>& widthAt);

// a line [px] wide in whole device pixels, at least one
int WholeLine(float px);
// [text] with ASCII and the Latin letters with accents in capitals
std::string UpperCase(const std::string& text);

// one cell for each of [total] steps, at most [maxCells]
int CellCount(int total, int maxCells = 24);
// how many of [cells] are lit for [lit] of [total]: at least one once anything is, and all of them only when everything is
int LitCellCount(int lit, int total, int cells);
// equal cells in whole pixels; the pixels left over widen the gaps between them
struct CellRow
{
    int CellWidth = 0, Gap = 0, Leftover = 0, Gaps = 0;
    int Start(int cell) const { return cell * (CellWidth + Gap) + (Gaps > 0 ? cell * Leftover / Gaps : 0); }
};
CellRow MakeCellRow(int width, int cells, int gap);
// the step of [steps] nearest [x] on a bar [width] wide, whose ends count from [reach] in
int SliderStepAt(float x, float width, float reach, int steps);

// the corners, clockwise from the top left, of a box with 45 degree cuts at its top right and bottom left, moved in by [inset]
struct CutOutline
{
    ImVec2 Points[8];
    int Count = 0;
};
CutOutline CutCorners(ImVec2 min, ImVec2 max, float topRight, float bottomLeft, float inset = 0);

// widths that fill [room]: the [wanted] ones and an equal share of the rest, or equal ones when they don't fit
std::vector<float> ShareWidths(const std::vector<float>& wanted, float room);

// How an item was pressed: let go before half a second (Short), or still held then (Long).
enum class PressKind { None, Short, Long };
// what HoldPress sees of an item in one frame
struct PressInput
{
    unsigned Item = 0;
    bool IsActivated = false, IsActive = false, IsHovered = false, IsFocused = false;
    // the mouse is what activated it, or else confirm (A, Space) or Enter, whichever went down in this frame
    bool IsByMouse = false, IsConfirmNew = false, IsEnterNew = false;
    bool IsEnterDown = false;
    double Now = 0;
    int Frame = 0;
};
// The one press going on, which counts only while its item is drawn every frame.
class ItemPress
{
public:
    PressKind Update(const PressInput& input);
    void Drop() { *this = {}; }
    bool IsHeld(unsigned item) const { return Item != 0 && Item == item; }

private:
    unsigned Item = 0;
    bool IsByMouse = false, IsByEnter = false;
    double StartedAt = 0;
    int LastFrame = 0;
    bool HasFired = false;
};

// The time of a motion that runs once, which starts with the first frame that asks, as the last one can be long ago.
class MotionTimer
{
public:
    void Start() { IsPending = true; }
    double ElapsedMs(double now);

private:
    bool IsPending = false;
    double StartedAt = -1e9;
};

// what moves once: a title slipping out of line, a picture appearing row by row or from the left, a tint, the art splitting in two
enum class MotionKind { Shear, Print, Wipe, TintFade, Split };
int MotionMs(MotionKind kind);
bool IsMotionAllowed(MotionKind kind, TerminalEffects effects);
// how far [kind] is, 0 to 1 with its easing, [elapsedMs] after it started; 1 where [effects] don't allow it
float MotionProgress(MotionKind kind, TerminalEffects effects, double elapsedMs);

}
