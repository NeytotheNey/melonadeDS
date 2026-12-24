// Rows and buttons the settings, a game's settings, the input setup and the Mods panels share.
#pragma once

#include <initializer_list>
#include <string>

#include "Terminal.h"

namespace Ui
{

// a line of dim text under the rows
void NoteText(App& app, const std::string& text);
// A settings row whose confirm deletes or resets something: [action] at its end in the danger color
bool DangerRow(App& app, const char* id, const char* title, const std::string& detail, const char* action, bool isDefault = false,
    bool enabled = true);
// DialogButtons at the end of a panel's rows (MakePanelScreen); returns the one pressed or -1
int PanelButtons(App& app, std::initializer_list<DialogButton> buttons);
// Left or Right pressed now, on the keyboard or a controller
bool IsPressedSideways(ImGuiDir direction);
// Left and Right do nothing until they're let go: for when the focus moves by itself, maybe onto a value that a held one would change
void IgnoreHeldSideways();

}
