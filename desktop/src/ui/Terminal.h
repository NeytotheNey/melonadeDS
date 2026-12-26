// The Terminal look's drawing and controls; sizes are in reference pixels (App::Px), positions, widths and lengths in window points
#pragma once

#include <initializer_list>
#include <string>
#include <vector>

#include "imgui.h"
#include "LineIcon.h"
#include "TerminalMath.h"

namespace Ui
{

class App;

// ---- text

// JetBrains Mono for App::Mono with TextAt, TextSize, Ellipsize and WrapLines (Widgets.h): ImGui's size of the design's 12, 13, 14 and 16
constexpr float MONO_12 = 12 * 1.32f; // hints, small labels
constexpr float MONO_13 = 13 * 1.32f; // summaries, values, tabs
constexpr float MONO_14 = 14 * 1.32f; // body, buttons
constexpr float MONO_16 = 16 * 1.32f; // titles of flat rows
// letter spacing in em: labels in capitals; box buttons and group labels
constexpr float LABEL_SPACING = 0.06f;
constexpr float WIDE_SPACING = 0.08f;
// Jersey 10's sizes for FitBig and WrapBig
constexpr float BIG_TITLE = 28;    // titles of settings rows and dialogs
constexpr float BIG_HEADING = 42;  // titles of narrow screens
constexpr float BIG_HEADLINE = 56; // a game's title beside its art
constexpr float BIG_SCREEN = 76;   // a screen's title

// the characters the look uses for icons; JetBrains Mono has them all
constexpr const char* ARROW_NEXT = "\xe2\x80\xba";
constexpr const char* ARROW_BACK = "\xe2\x80\xb9";
constexpr const char* TICK = "\xe2\x9c\x93";
constexpr const char* OPTIONS = "\xe2\x8b\xae";
constexpr const char* CLEAR = "\xc3\x97";

// mono text in capitals with [spacing] em between the letters; returns its size
ImVec2 LabelAt(App& app, float size, ImVec2 pos, ImU32 color, const std::string& text, float spacing = LABEL_SPACING);
ImVec2 LabelSize(App& app, float size, const std::string& text, float spacing = LABEL_SPACING);
// [text] in capitals, cut with an ellipsis to fit [width]
std::string FitLabel(App& app, float size, const std::string& text, float width, float spacing = LABEL_SPACING);
// the size and spacing at which all of [text] fits [width]: the ones given, else no spacing, else the largest smaller size
struct LabelFit { float Size, Spacing; };
LabelFit FitWholeLabel(App& app, float size, const std::string& text, float width, float spacing = LABEL_SPACING);

// A line of Jersey 10 with whole pixels, whose box is the letters and one font pixel (Pixel) above and below
struct BigLine
{
    std::string Text;
    int Pixels = 1;    // device pixels per font pixel
    float Pixel = 1;   // the same in window points
    float Spacing = 0; // window points
    ImVec2 Size;
};
// [text] near [size] (the design's), smaller until it fits [width] x [height]
BigLine FitBig(App& app, const std::string& text, float size, float width = FLT_MAX, float height = FLT_MAX, float spacing = 0);
// [text] at the size nearest [size] on at most [lines] lines of [width], the last one cut with an ellipsis
std::vector<BigLine> WrapBig(App& app, const std::string& text, float size, float width, int lines);
// how far apart those lines are, and where in that the capitals are in the middle
float BigLineHeight(const BigLine& line);
float BigLineTop(const BigLine& line);
// [pos] is the box's top left
void BigAt(App& app, const BigLine& line, ImVec2 pos, ImU32 color);

// ---- shapes, on whole pixels

// [v] reference pixels as a line's width: whole device pixels, at least one
float LineWidth(App& app, float v = 1);
// a position or length on the device's pixels
float Snap(App& app, float v);
ImVec2 Snap(App& app, ImVec2 v);
void FillAt(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color);
// A frame inside [min, max], [inset] in from it; the cuts are 45 degree corners at the top right and bottom left.
struct BoxLook
{
    ImU32 Fill = 0, Border = 0;
    float Width = 1, Inset = 0;
    float CutTopRight = 0, CutBottomLeft = 0;
};
void BoxAt(App& app, ImVec2 min, ImVec2 max, const BoxLook& look);
// [pos] is the top left of its [size] x [size] box
void LineIconAt(App& app, const LineIcon& icon, float size, ImVec2 pos, ImU32 color);
void DashedLineAt(App& app, float x0, float x1, float y, ImU32 color);
// a row's fill and the bar at its start
void ActiveRowAt(App& app, ImVec2 min, ImVec2 max);
// whole cells, [lit] of [total] in [color]; [height] is 12 for sliders, 8 for achievements, 6 in selectors
void CellBarAt(App& app, ImVec2 pos, float width, int lit, int total, ImU32 color, ImU32 off, float height = 12);
// the ON or OFF box, its right edge and middle at [end]; returns its width
float ToggleBoxAt(App& app, ImVec2 end, bool on, const RowInk& ink);

// ---- motion

// A motion that runs once from Start(); Progress() is 0 to 1 with its easing, 1 where the Effects setting doesn't allow it.
class Motion
{
public:
    explicit Motion(MotionKind kind) : Kind(kind) {}
    // it runs from the first Progress after this
    void Start(App&) { Timer.Start(); }
    // the menus keep drawing while it's under 1
    float Progress(App& app);

private:
    MotionKind Kind;
    MotionTimer Timer;
};
// Seconds that keep running, for a motion without an end, which keeps the menus drawing; 0 without full effects or while the window isn't the one in use
double LoopSeconds(App& app);

// ---- rows

// what a flat row shows at its end; Space leaves [EndWidth] for the caller to draw in
enum class RowEnd { None, Arrow, Value, Toggle, Check, Space };
struct FlatRowSpec
{
    std::string Title;
    std::string Summary;
    RowEnd End = RowEnd::Arrow;
    std::string Value;       // RowEnd::Value's text
    ImU32 ValueColor = 0;    // 0: the ink
    bool On = false;         // Toggle's and Check's state
    float EndWidth = 0;      // RowEnd::Space
    bool Enabled = true, Danger = false, Divider = true;
    bool Capitals = true;    // off for file names
    bool HasWarning = false; // the summary in the danger color
    float Height = 60;       // 76 in the library, 68 or 56 in a panel
    float LeadingWidth = 0;  // room for art at the start
    const char* Action = nullptr; // a second button at the end with its own focus (OPTIONS, CLEAR)
    bool CanHold = false;    // the press comes when it's let go, or as LongPressed after half a second, and a click leaves the focus
};
struct RowResult
{
    bool Pressed = false, LongPressed = false, ActionPressed = false;
    bool Focused = false, ActionFocused = false;
    bool Active = false;     // the row's focus look is on
    ImVec2 Min, Max;
    ImVec2 Leading, End;     // the top left of LeadingWidth's and EndWidth's room, whose height is the row's less 16
    ImU32 TitleColor = 0, DetailColor = 0;
};
// A row of a list: capitals over a summary, a dashed line under it.
RowResult FlatRow(App& app, const char* id, const FlatRowSpec& spec, bool isDefault = false);

enum class ControlPlace { End, EndOrBelow, Below };
struct SettingRowResult
{
    bool Pressed = false, Focused = false;
    RowInk Ink;
    ImVec2 Control;          // the control's top left
    float ControlWidth = 0;
};
// A settings row: [icon] in the title's color, a big title over a summary, and room for [controlWidth] x [controlHeight], which the caller draws.
SettingRowResult SettingRow(App& app, const char* id, const std::string& title, const std::string& summary, float controlWidth,
    float controlHeight, ControlPlace place, bool isDefault = false, bool enabled = true, const LineIcon* icon = nullptr);
// whether a row [width] wide has room for an icon before all of [title]
bool HasIconRoom(App& app, const std::string& title, float width, float controlWidth);
// A list setting's value between arrows, whose confirm opens the list of [values]; returns the new index (from the list, frames later) or -1
int SelectorRow(App& app, const char* id, const char* title, const char* summary, const std::vector<std::string>& values, int index,
    bool isDefault = false, bool isScale = false, bool enabled = true);
// All values side by side, or as swatches over their names, which Left and Right step; returns the new index or -1
int ChoicesRow(App& app, const char* id, const char* title, const char* summary, const std::vector<std::string>& values, int index,
    const std::vector<ImU32>& swatches = {}, bool isDefault = false);

// After an item, in place of its own press: confirm (A, Enter) or the mouse, held for Long.
PressKind HoldPress(App& app);

// ---- buttons, tabs, fields

struct BoxButtonSpec
{
    std::string Text;
    std::string Trailing;    // dim at the end, such as ARROW_NEXT
    float Width = 0;         // window points; 0 fits the text when Compact, else fills the region
    bool Compact = false;    // 44 high instead of 60
    bool Danger = false, Enabled = true;
};
bool BoxButton(App& app, const char* id, const BoxButtonSpec& spec, bool isDefault = false);
// The big filled button with cut corners and a hatch band; [size] is the letters' and [chip] names a controller button
bool ResumeButton(App& app, const char* id, const char* text, float width, float height, float size, const char* chip = nullptr,
    bool isDefault = false);
// The button that starts a game, with one cut corner, filled: with the accent in the dark theme, black in a light one.
bool PlayButton(App& app, const char* id, const char* text, float width, float height, float size, bool isDefault = false, bool enabled = true);

struct TabSpec
{
    std::string Text;
    std::string Count;       // after the text; may be empty
};
// Equal tabs over [width] between L and R boxes, 44 high; returns the tab clicked or -1 (L and R keys come through Screen::Tab)
int TabRow(App& app, ImVec2 pos, float width, const std::vector<TabSpec>& tabs, int selected);

// A box with a value under its label and over its note; true when chosen, and the caller opens the on-screen keyboard
struct TextFieldSpec
{
    std::string Label, Value, Placeholder, Note;
    bool IsError = false, Enabled = true;
};
bool TextField(App& app, const char* id, const TextFieldSpec& spec, bool isDefault = false);

// ---- page parts

// the space at the window's sides, which the header and the hints keep too
constexpr float SCREEN_MARGIN = 20;
constexpr float HEADER_HEIGHT = 88;

// A big word for an empty page over the reason, centered in the area; returns where an action [actionHeight] window points high goes (top middle).
ImVec2 Message(App& app, ImVec2 min, ImVec2 max, const char* word, const char* reason, float actionHeight = 0);

struct Dialog
{
    ImVec2 Min, Max;
    ImVec2 Content;          // the top left inside the frame; rows are ContentWidth wide and bring their own padding
    float ContentWidth = 0;
    float Bottom = 0;        // the content's end, over the buttons
};
constexpr float DIALOG_PADDING = 16;
constexpr float DIALOG_BUTTONS_HEIGHT = 68;
// A dialog's box in the middle of the window with [title], for content [contentHeight] window points high, cut to the window's height.
Dialog DrawDialogBox(App& app, const std::string& title, float width, float contentHeight, bool hasButtons);
struct DialogButton
{
    const char* Text;
    bool IsDefault = false, Danger = false, Enabled = true;
};
// The dialog's buttons at its bottom right; returns the one pressed or -1.
int DialogButtons(App& app, const Dialog& dialog, std::initializer_list<DialogButton> buttons);

}
