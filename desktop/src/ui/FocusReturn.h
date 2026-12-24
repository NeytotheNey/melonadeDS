// Gives the menus' focus back when ImGui has none left, or the keys would do nothing until a click.
#pragma once

namespace Ui
{

class FocusReturn
{
public:
    // Once a frame after ImGui::NewFrame: true when the screen has to focus its item, in the frame after a direction or a confirm without a focus.
    bool Update();
    // the next frame has to come for that
    bool IsPending() const { return IsAsked; }

private:
    bool IsAsked = false; // a frame later, so the press only brings the focus back
};

}
