// Text field and on-screen keyboard test screen (--open keyboard).
#include <algorithm>
#include <cstdio>

#include "Screens.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

class KeyboardTestScreen : public Screen
{
public:
    const char* Id() const override { return "keyboard"; }

    void Draw(App& app) override
    {
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        if (ScreenHeader(app, "Keyboard test", true))
            app.Pop();
        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(720));
        ImGui::SetCursorScreenPos(ImVec2(win.x + (size.x - width) / 2, win.y + app.Px(HEADER_HEIGHT)));
        ImGui::BeginChild("##field", ImVec2(width, app.Px(80)), ImGuiChildFlags_NavFlattened);
        TextFieldSpec spec;
        spec.Label = "Name";
        spec.Value = Text;
        spec.Placeholder = "(empty)";
        if (TextField(app, "##name", spec, true))
            app.OpenKeyboard(&Text, "Name");
        ImGui::EndChild();
        if (!app.KeyboardOpen() && Shown != Text)
        {
            // for scripted checks
            printf("ui: text \"%s\"\n", Text.c_str());
            Shown = Text;
        }
        FooterHints(app, {{"A|Enter", "Edit"}, {"B|Esc", "Back"}}, app.Terminal().Ground);
    }

private:
    std::string Text, Shown;
};

}

std::unique_ptr<Screen> MakeKeyboardTestScreen()
{
    return std::make_unique<KeyboardTestScreen>();
}

}
