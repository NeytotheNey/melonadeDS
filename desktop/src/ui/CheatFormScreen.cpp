// The form for one of the player's cheats: a name, a description and an Action Replay code (the app's CheatForm.kt).
#include <algorithm>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "CheatScreens.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "cheats/CheatCode.h"
#include "cheats/Cheats.h"

namespace Ui
{

namespace
{

constexpr size_t NAME_LENGTH = 200, DESCRIPTION_LENGTH = 2000, CODE_LENGTH = 20000;
constexpr float FIELD_HEIGHT = 92, CODE_LINES_HEIGHT = 128;
constexpr const char* BLANKS = " \t\r\n";

std::string Trimmed(const std::string& text)
{
    size_t start = text.find_first_not_of(BLANKS);
    return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(BLANKS) - start + 1);
}

class CheatFormScreen : public Screen
{
public:
    CheatFormScreen(int64_t folderId, const Frontend::Cheat& cheat) : FolderId(folderId), Edited(cheat)
    {
        Edited.Code = Shown = Frontend::FormatCheatCode(cheat.Code);
    }

    const char* Id() const override { return Edited.Id ? "cheats/edit" : "cheats/new"; }
    bool ShowsCovered() const override { return true; }

    void Draw(App& app) override
    {
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        if (ScreenHeader(app, Edited.Id ? "Edit cheat" : "New cheat", true))
            app.Pop();
        // typed or pasted text in the code's own shape once the keyboard is gone
        if (!app.KeyboardOpen() && Edited.Code != Shown)
            Edited.Code = Shown = Frontend::FormatCheatCode(Edited.Code);

        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(720)), top = win.y + app.Px(HEADER_HEIGHT);
        ImGui::SetCursorScreenPos(ImVec2(win.x + (size.x - width) / 2, top));
        ImGui::BeginChild("##form", ImVec2(width, std::max(win.y + size.y - FooterHeight(app) - top, 1.f)), ImGuiChildFlags_NavFlattened);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        TextFieldSpec name;
        name.Label = "Cheat name";
        name.Value = OneLine(Edited.Name, NAME_LENGTH);
        name.IsError = HasTried && Trimmed(Edited.Name).empty();
        name.Note = name.IsError ? "Cheat name cannot be empty" : "";
        if (Field(app, "##name", name, true))
            app.OpenKeyboard(&Edited.Name, "Cheat name", NAME_LENGTH);
        TextFieldSpec description;
        description.Label = "Description";
        description.Value = OneLine(Edited.Description, DESCRIPTION_LENGTH);
        if (Field(app, "##description", description, false))
            app.OpenKeyboard(&Edited.Description, "Description", DESCRIPTION_LENGTH);
        if (CodeField(app))
            app.OpenKeyboard(&Edited.Code, "Code", CODE_LENGTH);
        DrawButtons(app);
        ImGui::PopStyleVar();
        ImGui::EndChild();
        FooterHints(app, {{"A|Enter", "Edit"}, {"B|Esc", "Cancel"}}, app.Terminal().Ground);
    }

private:
    static bool Field(App& app, const char* id, const TextFieldSpec& spec, bool isDefault)
    {
        ImVec2 pos = ImGui::GetCursorScreenPos();
        bool isPressed = TextField(app, id, spec, isDefault);
        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + app.Px(FIELD_HEIGHT)));
        return isPressed;
    }

    // the code under its label, as many of its lines as fit
    bool CodeField(App& app)
    {
        const TerminalColors& c = app.Terminal();
        const char* error = !HasTried ? "" : Edited.Code.empty() ? "Code cannot be empty"
            : !Frontend::ParseCheatCode(Edited.Code)            ? "Code format is invalid: it takes pairs of 8 digits, XXXXXXXX YYYYYYYY"
                                                                : "";
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float width = ImGui::GetContentRegionAvail().x, label = FontPx(app, app.Mono, MONO_12) + app.Px(6);
        ImVec2 min(pos.x, pos.y + label), max(pos.x + width, min.y + app.Px(CODE_LINES_HEIGHT));
        bool isPressed = ImGui::InvisibleButton("##code", ImVec2(width, max.y - pos.y), ImGuiButtonFlags_EnableNav);
        app.TrackFocus(false);
        bool isFocused = ImGui::IsItemFocused();
        LabelAt(app, MONO_12, pos, *error ? c.Danger : c.Dim, "Code", WIDE_SPACING);
        BoxAt(app, min, max, {0, *error ? c.Danger : isFocused ? c.RowBar : c.SegmentLine, isFocused ? 2.f : 1.f});

        float line = FontPx(app, app.Mono, MONO_14), y = min.y + app.Px(8), x = min.x + app.Px(12);
        int room = std::max((int)((max.y - app.Px(8) - y) / line), 1), count = 1 + (int)std::count(Edited.Code.begin(), Edited.Code.end(), '\n');
        std::istringstream lines(Edited.Code.empty() ? "XXXXXXXX YYYYYYYY" : Edited.Code);
        std::string text;
        for (int i = 0; i < room && std::getline(lines, text); i++, y += line)
        {
            bool isMore = i == room - 1 && count > room;
            TextAt(app, app.Mono, MONO_14, ImVec2(x, y), isMore || Edited.Code.empty() ? c.Dim : c.Ink,
                isMore ? (std::to_string(count - i) + " more lines").c_str() : text.c_str());
        }
        if (*error)
            TextAt(app, app.Mono, MONO_12, ImVec2(pos.x, max.y + app.Px(6)), c.Danger, Ellipsize(app, app.Mono, MONO_12, error, width).c_str());
        ImGui::SetCursorScreenPos(ImVec2(pos.x, max.y + app.Px(32)));
        return isPressed;
    }

    void DrawButtons(App& app)
    {
        ImVec2 pos = ImGui::GetCursorScreenPos();
        BoxButtonSpec button;
        button.Compact = true;
        button.Text = "Save";
        button.Width = app.Px(140);
        if (BoxButton(app, "##save", button))
            Save(app);
        ImGui::SetCursorScreenPos(ImVec2(pos.x + button.Width + app.Px(8), pos.y));
        button.Text = "Cancel";
        if (BoxButton(app, "##cancel", button))
            app.Pop();
        ImGui::Dummy(ImVec2(1, app.Px(16)));
    }

    void Save(App& app)
    {
        HasTried = true;
        Frontend::Cheat cheat = Edited;
        cheat.Name = Trimmed(cheat.Name);
        cheat.Description = Trimmed(cheat.Description);
        std::replace(cheat.Code.begin(), cheat.Code.end(), '\n', ' ');
        if (cheat.Name.empty() || !Frontend::ParseCheatCode(cheat.Code))
            return;
        App* ui = &app;
        app.GetHost().Cheats->Change([cheat, folder = FolderId](Frontend::CheatDb& db) { return cheat.Id ? db.UpdateCheat(cheat) : db.AddCheat(folder, cheat); },
            [ui](bool isOk)
            {
                if (!isOk)
                    ui->Toast("Couldn't save the cheat");
            });
        printf("ui: cheat \"%s\" saved\n", OneLine(cheat.Name, NAME_LENGTH).c_str());
        app.Pop();
    }

    int64_t FolderId;
    Frontend::Cheat Edited;
    std::string Shown;
    // Save was pressed, so the fields say what's wrong with them
    bool HasTried = false;
};

}

std::unique_ptr<Screen> MakeCheatFormScreen(int64_t folderId, const Frontend::Cheat& cheat)
{
    return std::make_unique<CheatFormScreen>(folderId, cheat);
}

}
