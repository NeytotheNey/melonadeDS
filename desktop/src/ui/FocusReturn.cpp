#include "FocusReturn.h"

#include <initializer_list>

#include "imgui_internal.h"

namespace Ui
{

namespace
{

bool IsAnyFocusKeyPressed()
{
    for (ImGuiKey key : {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_Enter, ImGuiKey_KeypadEnter,
             ImGuiKey_Space, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight,
             ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown, ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight,
             ImGuiKey_GamepadFaceDown})
    {
        if (ImGui::IsKeyPressed(key, false))
            return true;
    }
    return false;
}

}

bool FocusReturn::Update()
{
    const ImGuiContext& g = *GImGui;
    bool isDue = IsAsked;
    IsAsked = (!g.NavWindow || g.NavId == 0) && IsAnyFocusKeyPressed();
    return isDue;
}

}
