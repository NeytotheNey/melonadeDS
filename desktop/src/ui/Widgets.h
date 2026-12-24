// The controls every screen uses, drawn the Terminal way (more in Terminal.h); their icons aren't drawn.
#pragma once

#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

#include "imgui.h"

namespace Ui
{

class App;

// ImGui's size for [size] reference pixels of [font]
float FontPx(App& app, ImFont* font, float size);
// text with one of the app's fonts at [size] reference pixels; returns its size in window pixels
ImVec2 TextAt(App& app, ImFont* font, float size, ImVec2 pos, ImU32 color, const char* text, float wrapWidth = 0);
ImVec2 TextSize(App& app, ImFont* font, float size, const char* text, float wrapWidth = 0);
// [text] cut with an ellipsis to fit [width] window pixels
std::string Ellipsize(App& app, ImFont* font, float size, const std::string& text, float width);
void IconAt(App& app, ImWchar icon, float size, ImVec2 center, ImU32 color);
// text slanted like italics (the glyphs sheared, since no font here has an italic face); returns its size like TextAt
ImVec2 ItalicTextAt(App& app, ImFont* font, float size, ImVec2 pos, ImU32 color, const char* text);
// [text] on at most [lines] lines of [width] window pixels, broken at spaces where it can, the last line cut with an ellipsis
std::vector<std::string> WrapLines(App& app, ImFont* font, float size, const std::string& text, float width, int lines);

// the focus frame inside [min, max] (window pixels), always square
void FocusRing(App& app, ImDrawList* draw, ImVec2 min, ImVec2 max, float rounding);

// A line of a menu: capitals, a hint at the end or under them, and a tick with Icon::Check and [isDefault] (a list's picked one); true when chosen
bool MenuRow(App& app, const char* id, ImWchar icon, const char* label, const char* hint, bool isDefault = false, bool enabled = true);
// A settings row with an ON or OFF box, faded and unfocusable when disabled; true when chosen (the caller flips the value)
bool ToggleRow(App& app, const char* id, ImWchar icon, const char* label, const char* detail, bool value, bool isDefault = false,
    bool enabled = true);
// A settings row with a value between arrows: confirm or Right gives 1, Left -1, else 0; [confirmed] sets instead of stepping.
int ChoiceRow(App& app, const char* id, ImWchar icon, const char* label, const char* value, bool isDefault = false, const char* detail = nullptr,
    bool* confirmed = nullptr);
// A settings row with a bar of cells for [stepCount] steps; returns the step on mouse release, else -1.
int SliderRow(App& app, const char* id, ImWchar icon, const char* label, const std::function<std::string(int step)>& format, int step,
    int stepCount, bool isDefault = false);
// A settings row that opens something: a second line (a folder, a binding) and an arrow; true when chosen
bool DetailRow(App& app, const char* id, ImWchar icon, const char* label, const char* detail, bool isDefault = false, bool enabled = true);
// Tabs as wide as their text between L and R boxes, scrolling when they don't fit (TabRow has equal ones); returns the tab clicked or -1.
int TabStrip(App& app, ImVec2 pos, float width, const char* const* labels, int count, int selected);
// A large button, filled or a box; [width] 0 is the region's width
bool BigButton(App& app, const char* id, ImWchar icon, const char* label, const char* detail, bool filled, float width = 0,
    bool isDefault = false);
// The label over a group of rows, with a dashed line to the end
void SectionLabel(App& app, const char* text);

// The header of a full-window screen: the title, a line, and a BACK box (true when it's clicked)
bool ScreenHeader(App& app, const char* title, bool backArrow, const char* subtitle = nullptr);

// Button hints as (button, action) pairs, the keyboard's after a '|' ("A|Enter"); one that isn't shown keeps its place
struct Hint { const char* Button; const char* Action; bool IsShown = true; };
// [left]: where the bar starts, from the window's left edge
void FooterHints(App& app, std::initializer_list<Hint> hints, ImU32 background, float left = 0);
float FooterHeight(App& app);

}
