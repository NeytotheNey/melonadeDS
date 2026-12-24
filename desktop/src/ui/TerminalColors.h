// The Terminal look's colors, as the app's TerminalColors.kt has them, and the player's choices for it; plain data, tested without ImGui.
#pragma once

#include <string>

#include "imgui.h"
#include "Theme.h"

namespace Ui
{

enum class TerminalAccent { Melon, Orange, Cyan, Pink, Count };
// how much the menus move: everything, only short wipes, or nothing
enum class TerminalEffects { Full, Low, Off };

// what the player chose for the look; light or dark is desktop_theme, and so is Manila, which only the light theme shows
struct TerminalStyle
{
    TerminalAccent Accent = TerminalAccent::Melon;
    TerminalEffects Effects = TerminalEffects::Full;
    bool Crests = true;
    bool Manila = false;
};

// terminal_accent's and terminal_effects' stored values, the app's; a missing or unknown one is Melon and Full
TerminalAccent AccentFromSetting(const std::string& value);
TerminalEffects EffectsFromSetting(const std::string& value);

struct TerminalColors
{
    bool Dark;
    ImU32 Ground;
    // Ink is for titles
    ImU32 Ink, Text, Dim, Line, CellOff;
    // only a fill in the light theme, where it's too pale for text on the ground
    ImU32 Accent, OnAccent;
    // the open tab, a picked value and ON
    ImU32 Selected, OnSelected;
    // a tab or value that isn't picked
    ImU32 SegmentLine, SegmentText;
    ImU32 Pressed;
    // the row with the focus
    ImU32 RowFill, RowBar, RowTitle, RowDetail;
    ImU32 ResumeFill, ResumeInk, ResumeHatch;
    // the big title whose halves are out of line, and the fringe of its upper and lower half
    ImU32 ShearInk, ShearLeft, ShearRight;
    // the box where a slot or a game has no picture
    ImU32 PictureEmpty;
    ImU32 Danger, DsTag, GbaTag;
};

// the accent's fill color, the same in every theme
ImU32 AccentColor(TerminalAccent accent);
// [manila]: the light theme on the cream yellow of a manila folder
TerminalColors MakeTerminalColors(bool dark, TerminalAccent accent, bool manila = false);
// the same colors in the Material roles, for the screens that still use those
Palette PaletteFrom(const TerminalColors& colors);

// the colors of a settings row's parts; [active] is while it has the focus or is pressed
struct RowInk
{
    RowInk(const TerminalColors& colors, bool active);
    ImU32 Title, Detail, Value, Box, BoxText, Selected, OnSelected, Pressed, CellOff;
};

}
