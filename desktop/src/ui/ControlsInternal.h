// What Widgets.cpp and TerminalControls.cpp share; the screens use Widgets.h and Terminal.h.
#pragma once

#include "imgui.h"

namespace Ui
{

class App;

constexpr float SELECTOR_WIDTH = 288;

// an invisible item at the cursor; true when chosen, and a disabled one can't be focused or chosen; a click may leave the focus alone
bool RowItem(const char* id, ImVec2 size, bool enabled, bool focusesOnClick = true);
bool PressedLeft();
bool PressedRight();
// the last item's fill: with the focus, or under the mouse
void RowBackAt(App& app, ImVec2 min, ImVec2 max, bool active);

// which arrows can step, and a cell bar under the value when [Total] isn't 0
struct SelectorState
{
    bool HasPrevious = true, HasNext = true;
    int Lit = 0, Total = 0;
};
// SelectorRow for one [value]: 1 or -1 for a step, else 0; without [confirmed], confirm steps too
int SelectorRowWith(App& app, const char* id, const char* title, const char* summary, const char* value, const SelectorState& state,
    bool isDefault, bool enabled, bool* confirmed);

}
