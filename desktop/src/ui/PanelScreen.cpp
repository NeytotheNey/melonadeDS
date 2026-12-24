// A centered card over the dimmed screen with a title, text and caller-drawn rows.
#include <algorithm>

#include "Screens.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

class PanelScreen : public Screen
{
public:
    PanelScreen(std::string id, std::string title, std::string body, std::function<void(App&)> rows)
        : Name(std::move(id)), Title(std::move(title)), Body(std::move(body)), Rows(std::move(rows))
    {
    }

    const char* Id() const override { return Name.c_str(); }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }

    void Draw(App& app) override
    {
        const TerminalColors& c = app.Terminal();
        float padding = app.Px(DIALOG_PADDING), width = std::min(ImGui::GetWindowSize().x - 2 * padding, app.Px(560));
        float textW = width - 2 * padding;
        float bodyH = Body.empty() ? 0 : TextSize(app, app.Mono, MONO_14, Body.c_str(), textW).y + app.Px(12);
        // the rows' height from the last frame (a guess on the first), the card no taller than the window
        float rowsH = RowsHeight > 0 ? RowsHeight : app.Px(240);
        Dialog dialog = DialogBox(app, Title, 560, bodyH + rowsH, false);
        if (!Body.empty())
            TextAt(app, app.Mono, MONO_14, ImVec2(dialog.Min.x + padding, dialog.Content.y), c.Text, Body.c_str(), textW);

        ImGui::SetCursorScreenPos(ImVec2(dialog.Content.x, dialog.Content.y + bodyH));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##rows", ImVec2(dialog.ContentWidth, std::max(dialog.Bottom - dialog.Content.y - bodyH, 1.f)), ImGuiChildFlags_NavFlattened);
        float top = ImGui::GetCursorPosY();
        if (Rows)
            Rows(app);
        RowsHeight = ImGui::GetCursorPosY() - top;
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }

private:
    std::string Name, Title, Body;
    std::function<void(App&)> Rows;
    float RowsHeight = 0;
};

}

std::unique_ptr<Screen> MakePanelScreen(const std::string& id, const std::string& title, const std::string& body, std::function<void(App&)> rows)
{
    return std::make_unique<PanelScreen>(id, title, body, std::move(rows));
}

}
