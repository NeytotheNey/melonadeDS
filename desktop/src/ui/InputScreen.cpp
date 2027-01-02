// Input setup: bindings per device, primary and alternate, as the app's InputConfig.
#include <algorithm>
#include <cmath>

#include "imgui_internal.h"
#include "Input.h"
#include "Screens.h"
#include "SettingsRows.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

using Frontend::Action;
using Frontend::Input;

const Action kDsButtons[] = {Action::A, Action::B, Action::X, Action::Y, Action::L, Action::R, Action::Start, Action::Select, Action::Up,
    Action::Down, Action::Left, Action::Right, Action::TouchTap};
const Action kHotkeys[] = {Action::Pause, Action::FastForwardHold, Action::FastForward, Action::QuickSave, Action::QuickLoad,
    Action::SwapScreens, Action::DetachScreens, Action::Screenshot, Action::Fullscreen, Action::Rewind, Action::WideCameraZoom,
    Action::ToggleLid, Action::ToggleMicrophone, Action::Reset};
constexpr float PAGE_WIDTH = 860;
constexpr float WIDE_MIN_WIDTH = 520;

class InputScreen : public Screen
{
public:
    explicit InputScreen(const std::string& setId) : SetId(setId) {}

    const char* Id() const override { return "input"; }
    bool ShowsCovered() const override { return true; }

    void Tab(App& app, int direction) override
    {
        Input* input = app.GetHost().Input;
        if (!input || input->Capturing())
            return;
        std::vector<std::string> ids = input->DeviceIds(SetId);
        int index = (int)(std::find(ids.begin(), ids.end(), Device) - ids.begin());
        if (index >= (int)ids.size())
            index = 0;
        SelectDevice(ids[(index + direction + (int)ids.size()) % (int)ids.size()]);
    }

    bool Back(App& app) override
    {
        Input* input = app.GetHost().Input;
        if (input && input->Capturing())
        {
            input->CancelCapture();
            return true;
        }
        return false;
    }

    void Clear(App& app) override
    {
        Input* input = app.GetHost().Input;
        if (!input || input->Capturing() || FocusedAction < 0)
            return;
        input->SetBinding(SetId, Device, (Action)FocusedAction, FocusedAlt, Frontend::Binding());
    }

    void Draw(App& app) override
    {
        Input* input = app.GetHost().Input;
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        bool isGone = input && !SetId.empty() && !input->FindSet(SetId);
        if ((ScreenHeader(app, "Buttons and hotkeys", true) && !(input && input->Capturing())) || isGone)
            app.Pop();
        if (!input || isGone)
            return;
        if (Device.empty())
        {
            Device = input->LastDeviceId();
            printf("ui: input device %s\n", Device.c_str());
        }
        // a capture moved to another device (its L / R pressed during it): the page follows
        if (input->Capturing() && input->CaptureDeviceId() != Device)
        {
            Device = input->CaptureDeviceId();
            printf("ui: input device %s\n", Device.c_str());
        }
        const Frontend::DeviceProfile* mapping = input->Mapping(SetId, Device);
        if (!mapping)
        {
            Device = "keyboard";
            mapping = input->Mapping(SetId, Device);
        }
        // a copy, as a change below can move the set's devices
        const Frontend::DeviceProfile profile = *mapping;
        switch (input->TakeCaptureResult())
        {
        case Input::CaptureResult::TimedOut: app.Toast("Nothing was pressed, the binding stays as it was"); break;
        default: break;
        }

        // a click on the overlay or its Cancel took the focus from the binding
        bool capturing = input->Capturing();
        if (WasCapturing && !capturing)
        {
            WantFocus = true;
            FocusId = CaptureItem;
        }
        WasCapturing = capturing;
        // opened, back on top or on another device: the focus is about to move
        if (WantFocus)
            IgnoreHeldSideways();

        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(PAGE_WIDTH)), x = Snap(app, win.x + (size.x - width) / 2);
        float y = win.y + app.Px(HEADER_HEIGHT);
        // without profiles there's nothing to tell Default from
        if (!input->Sets().empty())
        {
            TextAt(app, app.Mono, MONO_14, ImVec2(x, y), app.Terminal().Text,
                Ellipsize(app, app.Mono, MONO_14, "Profile: " + input->SetName(SetId), width).c_str());
            y += app.Px(30);
        }
        DrawDevices(app, *input, ImVec2(x, y), width);
        y += app.Px(44 + 12);

        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        if (ResetScroll)
        {
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
            ResetScroll = false;
        }
        if (capturing)
            ImGui::BeginDisabled();
        ImGui::BeginChild("##bindings", ImVec2(width, win.y + size.y - FooterHeight(app) - app.Px(10) - y), ImGuiChildFlags_NavFlattened);
        FocusedAction = -1;
        DrawProfileRows(app, *input, profile);
        DrawBindings(app, *input, profile);
        ImGui::EndChild();
        if (capturing)
            ImGui::EndDisabled();
        ImGui::PopStyleVar();

        FooterHints(app, {{"X|Del", "Clear", FocusedAction >= 0}, {"L/R|Q/W", "Device"}, {"A|Enter", FocusedAction >= 0 ? "Bind" : "Select"},
            {"B|Esc", "Back"}}, app.Terminal().Ground);
        if (capturing)
            DrawCapture(app, *input, profile);
    }

private:
    void SelectDevice(const std::string& id)
    {
        Device = id;
        ConfirmReset = false;
        WantFocus = true;
        FocusId = 0;
        ResetScroll = true;
        printf("ui: input device %s\n", Device.c_str());
        fflush(stdout);
    }

    // the devices as tabs, at most as many around the open one as keep readable names
    void DrawDevices(App& app, Input& input, ImVec2 pos, float width)
    {
        std::vector<std::string> ids = input.DeviceIds(SetId);
        int count = (int)ids.size(), index = std::min((int)(std::find(ids.begin(), ids.end(), Device) - ids.begin()), count - 1);
        int shown = std::min(std::max((int)(width / app.Px(240)), 3), count);
        int first = std::clamp(index - shown / 2, 0, count - shown);
        std::vector<TabSpec> tabs;
        for (int i = first; i < first + shown; i++)
        {
            const Frontend::DeviceProfile* device = input.Mapping(SetId, ids[i]);
            tabs.push_back({!device ? ids[i] : device->Keyboard ? "Keyboard" : device->Name, ""});
        }
        int clicked = TabRow(app, pos, width, tabs, index - first);
        if (clicked >= 0 && first + clicked != index && !input.Capturing())
            SelectDevice(ids[first + clicked]);
    }

    void DrawProfileRows(App& app, Input& input, const Frontend::DeviceProfile& profile)
    {
        if (!profile.Keyboard)
        {
            // in FaceLayout's order
            int picked = SelectorRow(app, "##layout", "Face buttons", "Where the DS's A, B, X and Y are on this controller",
                {"Nintendo: A on the right", "Positional: A at the bottom"}, profile.Layout == Frontend::FaceLayout::Nintendo ? 0 : 1);
            if (picked >= 0)
                input.SetLayout(SetId, Device, picked == 0 ? Frontend::FaceLayout::Nintendo : Frontend::FaceLayout::Positional);
        }
        std::string status = profile.Keyboard ? "" : profile.Name + (input.IsConnected(Device) ? ", connected" : ", not connected");
        bool isPressed = DangerRow(app, "##reset", ConfirmReset ? "Press again to reset every binding" : "Reset to defaults", status, "Reset");
        if (!ImGui::IsItemFocused())
            ConfirmReset = false;
        else if (isPressed && ConfirmReset)
        {
            input.ResetDefaults(SetId, Device);
            app.Toast(profile.Name + ": back to the defaults");
            ConfirmReset = false;
        }
        else if (isPressed)
            ConfirmReset = true;
    }

    void DrawBindings(App& app, Input& input, const Frontend::DeviceProfile& profile)
    {
        SectionLabel(app, "DS buttons");
        for (Action action : kDsButtons)
            BindingRow(app, input, profile, action);
        SectionLabel(app, "Hotkeys");
        for (Action action : kHotkeys)
            BindingRow(app, input, profile, action);
        NoteText(app, profile.Keyboard
            ? "Keyboard combos (Ctrl + S) fire at once. The F-keys F2 to F8 and F10, P and Ctrl + R keep their own jobs unless you bind them here."
            : "Controller combos fire once held for half a second, so the game's own combos still reach it. The right stick moves the touch cursor "
              "unless something here uses it; with the wide camera on it pans the camera, and its click switches it between the two.");
    }

    // the action's name and its two bindings in boxes, which are under the name in a narrow window
    void BindingRow(App& app, Input& input, const Frontend::DeviceProfile& profile, Action action)
    {
        const TerminalColors& c = app.Terminal();
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float width = ImGui::GetContentRegionAvail().x, padding = app.Px(16), gap = app.Px(8), box = app.Px(44);
        bool isWide = width >= app.Px(WIDE_MIN_WIDTH);
        float titleHeight = FontPx(app, app.Mono, MONO_16), height = Snap(app, isWide ? app.Px(60) : titleHeight + box + app.Px(26));
        float labelWidth = isWide ? std::floor((width - 2 * padding) * 0.36f) : width - 2 * padding;
        float left = pos.x + padding + (isWide ? labelWidth + gap : 0), boxWidth = std::floor((pos.x + width - padding - left - gap) / 2);
        float top = isWide ? pos.y + (height - box) / 2 : pos.y + app.Px(8 + 6) + titleHeight;

        // the boxes first, since the row is lit when one of them has the focus
        ImVec2 mins[2];
        bool isFocused[2], isHovered[2];
        for (int alt = 0; alt < 2; alt++)
        {
            mins[alt] = ImVec2(left + alt * (boxWidth + gap), top);
            ImGui::SetCursorScreenPos(mins[alt]);
            char id[48];
            snprintf(id, sizeof(id), "##%s_%d", Frontend::ActionKey(action), alt);
            bool isPressed = ImGui::InvisibleButton(id, ImVec2(boxWidth, box), ImGuiButtonFlags_EnableNav);
            // A's primary binding has the focus when the screen opens and when the device changes
            app.TrackFocus(action == Action::A && alt == 0);
            isFocused[alt] = ImGui::IsItemFocused();
            isHovered[alt] = ImGui::IsItemHovered();
            if (isFocused[alt])
            {
                FocusedAction = (int)action;
                FocusedAlt = alt != 0;
            }
            if (isPressed && !input.Capturing())
            {
                CaptureAction = (int)action;
                CaptureAlt = alt != 0;
                CaptureItem = ImGui::GetItemID();
                input.BeginCapture(SetId, Device, action, alt != 0);
            }
        }

        bool isActive = isFocused[0] || isFocused[1];
        ImVec2 end(pos.x + width, pos.y + height);
        if (isActive)
            ActiveRowAt(app, pos, end);
        DashedLineAt(app, pos.x, end.x, end.y - LineWidth(app), c.Line);
        LabelAt(app, MONO_16, ImVec2(pos.x + padding, isWide ? pos.y + (height - titleHeight) / 2 : pos.y + app.Px(8)), isActive ? c.RowTitle : c.Ink,
            FitLabel(app, MONO_16, Frontend::ActionLabel(action), labelWidth));
        const auto& bindings = profile.Map[(int)action];
        for (int alt = 0; alt < 2; alt++)
            BindingBox(app, alt ? bindings.Alt : bindings.Primary, profile, mins[alt], ImVec2(mins[alt].x + boxWidth, mins[alt].y + box),
                isFocused[alt], isHovered[alt], isActive);
        ImGui::SetCursorScreenPos(pos);
        ImGui::Dummy(ImVec2(1, height));
    }

    void BindingBox(App& app, const Frontend::Binding& binding, const Frontend::DeviceProfile& profile, ImVec2 min, ImVec2 max, bool isFocused,
        bool isHovered, bool isRowActive)
    {
        const TerminalColors& c = app.Terminal();
        RowInk ink(c, isRowActive);
        BoxAt(app, min, max, {isHovered && !isFocused ? c.Pressed : 0, isFocused ? c.RowBar : ink.Box, isFocused ? 2.f : 1.f});
        std::string text = FitLabel(app, MONO_13, binding.Empty() ? "Not set" : Frontend::BindingLabel(binding, profile), max.x - min.x - app.Px(16));
        ImVec2 size = LabelSize(app, MONO_13, text);
        LabelAt(app, MONO_13, ImVec2((min.x + max.x - size.x) / 2, (min.y + max.y - size.y) / 2), binding.Empty() ? ink.BoxText : ink.Value, text);
    }

    // over everything while an input is read; a window of its own, as the rows' window is drawn over this screen's
    void DrawCapture(App& app, Input& input, const Frontend::DeviceProfile& profile)
    {
        const TerminalColors& c = app.Terminal();
        ImVec2 min = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        ImGui::SetCursorScreenPos(min);
        ImGui::BeginChild("##capture", size, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        FillAt(ImGui::GetWindowDrawList(), min, ImVec2(min.x + size.x, min.y + size.y), WithAlpha(c.Ground, 0.9f));

        float room = size.x - 2 * app.Px(SCREEN_MARGIN), middle = min.x + size.x / 2, line = FontPx(app, app.Mono, MONO_14), gap = app.Px(16);
        BigLine title = FitBig(app, "WAITING FOR INPUT\xe2\x80\xa6", 66, room);
        // what's held so far keeps its place, so nothing moves with the first press
        std::string held = input.CaptureText();
        BigLine combo = FitBig(app, held.empty() ? " " : held, BIG_HEADING, room);
        float y = min.y + (size.y - title.Size.y - combo.Size.y - 3 * line - app.Px(44) - 5 * gap) / 2;
        auto text = [&](const std::string& words, ImU32 color)
        {
            std::string fitted = Ellipsize(app, app.Mono, MONO_14, words, room);
            TextAt(app, app.Mono, MONO_14, ImVec2(middle - TextSize(app, app.Mono, MONO_14, fitted.c_str()).x / 2, y), color, fitted.c_str());
            y += line + gap;
        };
        BigAt(app, title, ImVec2(middle - title.Size.x / 2, y), c.Ink);
        y += title.Size.y + gap;
        // which device it waits for, said in full: a press on another one does nothing but the hint below
        text(std::string(profile.Keyboard ? "Press a key for " : "Press a button on " + profile.Name + " for ")
            + Frontend::ActionLabel((Action)CaptureAction) + (CaptureAlt ? " (alternate)" : ""), c.Text);
        BigAt(app, combo, ImVec2(middle - combo.Size.x / 2, y), c.Dark ? c.Accent : c.Ink);
        y += combo.Size.y + gap;
        std::string hint = input.CaptureHint();
        text(hint.empty() ? "Hold several together for a combo, then let go." : hint, hint.empty() ? c.Dim : c.Danger);
        text("Cancels in " + std::to_string((int)std::ceil(input.CaptureSecondsLeft())) + " s, or with " + (profile.Keyboard ? "a controller's B" : "Esc"),
            c.Dim);

        // for the mouse, since the keys and buttons are being read
        BoxButtonSpec cancel;
        cancel.Text = "Cancel";
        cancel.Compact = true;
        cancel.Width = app.Px(120);
        ImGui::SetCursorScreenPos(ImVec2(middle - cancel.Width / 2, y));
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        if (BoxButton(app, "##cancel", cancel))
            input.CancelCapture();
        ImGui::PopItemFlag();
        ImGui::EndChild();
    }

    // the profile whose bindings these are, empty for Default
    const std::string SetId;
    // the device whose page is shown: on opening, the one used last (the pad that chose the row, say)
    std::string Device;
    int FocusedAction = -1;
    bool FocusedAlt = false;
    int CaptureAction = 0;
    bool CaptureAlt = false;
    // the binding's box, for the focus once the capture is over
    ImGuiID CaptureItem = 0;
    bool WasCapturing = false;
    bool ConfirmReset = false;
    bool ResetScroll = true;
};

}

std::unique_ptr<Screen> MakeInputScreen(const std::string& setId)
{
    return std::make_unique<InputScreen>(setId);
}

}
