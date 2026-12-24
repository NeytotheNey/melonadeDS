#include "SettingsRows.h"

#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

void NoteText(App& app, const std::string& text)
{
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x - app.Px(32);
    ImVec2 size = TextAt(app, app.Mono, MONO_12, ImVec2(pos.x + app.Px(16), pos.y + app.Px(8)), app.Terminal().Dim, text.c_str(), width);
    ImGui::Dummy(ImVec2(1, size.y + app.Px(16)));
}

bool DangerRow(App& app, const char* id, const char* title, const std::string& detail, const char* action, bool isDefault, bool enabled)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 size = LabelSize(app, MONO_13, action);
    SettingRowResult row = SettingRow(app, id, title, detail, size.x / app.GetScale(), size.y / app.GetScale(), ControlPlace::End, isDefault, enabled);
    // the light theme's focus fill is the accent, on which red doesn't show
    bool isOnFill = row.Focused && !c.Dark;
    LabelAt(app, MONO_13, row.Control, !enabled ? row.Ink.BoxText : isOnFill ? c.Ink : c.Danger, action);
    return row.Pressed;
}

int PanelButtons(App& app, std::initializer_list<DialogButton> buttons)
{
    ImVec2 pos = ImGui::GetCursorScreenPos();
    Dialog place;
    place.Max = ImVec2(pos.x + ImGui::GetContentRegionAvail().x, pos.y + app.Px(DIALOG_BUTTONS_HEIGHT));
    int pressed = DialogButtons(app, place, buttons);
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(ImVec2(1, app.Px(DIALOG_BUTTONS_HEIGHT)));
    return pressed;
}

bool IsPressedSideways(ImGuiDir direction)
{
    bool isLeft = direction == ImGuiDir_Left;
    return ImGui::IsKeyPressed(isLeft ? ImGuiKey_LeftArrow : ImGuiKey_RightArrow)
        || ImGui::IsKeyPressed(isLeft ? ImGuiKey_GamepadDpadLeft : ImGuiKey_GamepadDpadRight)
        || ImGui::IsKeyPressed(isLeft ? ImGuiKey_GamepadLStickLeft : ImGuiKey_GamepadLStickRight);
}

}
