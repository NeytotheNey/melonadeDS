// A menu screen; open screens are a stack in Ui::App, each made through ui/Screens.h.
#pragma once

#include "imgui.h"

namespace Ui
{

class App;

class Screen
{
public:
    virtual ~Screen() = default;

    // the ImGui window's name, and the screen's name for --open
    virtual const char* Id() const = 0;
    // drawn over the game, which shows dimmed behind it; otherwise the screen fills the window
    virtual bool Overlay() const { return false; }
    // whether what is under an overlay is dimmed: not under the layout editor and the library's menu
    virtual bool Dims() const { return true; }
    // Start or Guide go to the screen's MenuButton even while a game runs, instead of back to the game
    virtual bool OwnsMenuButton() const { return false; }
    // drawn with the dark colors in the light theme too
    virtual bool IsAlwaysDark() const { return false; }
    // a dialog: the screen under it stays in sight if that one's ShowsCovered says so
    virtual bool IsDialog() const { return false; }
    // Draw may run while a dialog is on top: the screen has no focus and gets no mouse then, so it must not read keys itself
    virtual bool ShowsCovered() const { return false; }
    // the screen waits for another thread's result, so it's drawn each pass
    virtual bool IsWaiting() const { return false; }
    // the screen's contents, inside its full-window ImGui window (cursor at the top left, no padding)
    virtual void Draw(App& app) = 0;
    // Back (B, Esc, Backspace): true when the screen handled it, otherwise it's closed
    virtual bool Back(App&) { return false; }
    // L / R (Q / W, Page Up / Page Down)
    virtual void Tab(App&, int /*direction*/) {}
    // X (Delete): clears what has the focus, where a screen has something to clear
    virtual void Clear(App&) {}
    // the keyboard's X is Clear too: only for a harmless one (the library's search), as X is the DS's A in a game
    virtual bool TakesXKey() const { return false; }
    // the Delete key, which is Clear unless a screen gives it a meaning of its own (the layout editor: remove the selected screen)
    virtual void DeleteKey(App& app) { Clear(app); }
    // Y (Y)
    virtual void Extra(App&) {}
    // Select (I)
    virtual void Details(App&) {}
    // Start or Guide (M) while no game runs (with one, they go back to it): the library opens its menu
    virtual void MenuButton(App&) {}

    // App's: which item has the focus, to give it back when the screen is on top again, and whether it has to be set
    ImGuiID FocusId = 0;
    // Hold the focused item for a few frames because ImGui's first-item focus arrives a frame later.
    ImGuiID RefocusId = 0;
    int RefocusFrames = 0;
    bool WantFocus = true;
};

}
