// The menus' Material 3 controls with a focus ring; each is an ImGui item, sized in reference pixels.
#pragma once

#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

#include "imgui.h"

namespace Ui
{

class App;

// text with one of the app's fonts at [size] reference pixels; returns its size in window pixels
ImVec2 TextAt(App& app, ImFont* font, float size, ImVec2 pos, ImU32 color, const char* text, float wrapWidth = 0);
ImVec2 TextSize(App& app, ImFont* font, float size, const char* text, float wrapWidth = 0);
// [text] cut with an ellipsis to fit [width] window pixels
std::string Ellipsize(App& app, ImFont* font, float size, const std::string& text, float width);
void IconAt(App& app, ImWchar icon, float size, ImVec2 center, ImU32 color);
// text slanted like italics (the glyphs sheared, since the app's Roboto has no italic face here); returns its size like TextAt
ImVec2 ItalicTextAt(App& app, ImFont* font, float size, ImVec2 pos, ImU32 color, const char* text);
// [text] on at most [lines] lines of [width] window pixels, broken at spaces where it can, the last line cut with an ellipsis
std::vector<std::string> WrapLines(App& app, ImFont* font, float size, const std::string& text, float width, int lines);

// the focus ring around [min, max] (window pixels)
void FocusRing(App& app, ImDrawList* draw, ImVec2 min, ImVec2 max, float rounding);

// A row of a menu list, the width of the region: icon, label, and a hint on the right ([hint] may be null); true when chosen
bool MenuRow(App& app, const char* id, ImWchar icon, const char* label, const char* hint, bool isDefault = false, bool enabled = true);
// A row with an on/off switch, faded and unfocusable when disabled; true when chosen (the caller flips the value)
bool ToggleRow(App& app, const char* id, ImWchar icon, const char* label, const char* detail, bool value, bool isDefault = false,
    bool enabled = true);
// A value row: confirm or Right gives 1, Left -1, else 0; [confirmed] sets instead of stepping.
int ChoiceRow(App& app, const char* id, ImWchar icon, const char* label, const char* value, bool isDefault = false, const char* detail = nullptr,
    bool* confirmed = nullptr);
// A slider row with [stepCount] steps; returns the step on mouse release, else -1.
int SliderRow(App& app, const char* id, ImWchar icon, const char* label, const std::function<std::string(int step)>& format, int step,
    int stepCount, bool isDefault = false);
// A row with a label over a second line (a folder, a binding), and a chevron; true when chosen
bool DetailRow(App& app, const char* id, ImWchar icon, const char* label, const char* detail, bool isDefault = false, bool enabled = true);
// Scrollable tabs between bumper caps; returns the tab clicked or -1.
int TabStrip(App& app, ImVec2 pos, float width, const char* const* labels, int count, int selected);
// A large button, filled (primary container) or tonal (surface container); [width] 0 is the region's width
bool BigButton(App& app, const char* id, ImWchar icon, const char* label, const char* detail, bool filled, float width = 0,
    bool isDefault = false);
// A small heading over a group of rows
void SectionLabel(App& app, const char* text);

// The header of a full-window screen: a back arrow (true when it's clicked) and the title
bool ScreenHeader(App& app, const char* title, bool backArrow);

// Button hints as (button, action) pairs; keyboard form follows a '|' ("A|Enter").
struct Hint { const char* Button; const char* Action; };
// [left]: where the bar starts, from the window's left edge
void FooterHints(App& app, std::initializer_list<Hint> hints, ImU32 background, float left = 0);
float FooterHeight(App& app);

}
