// The dialogs over the dimmed screen: one with a title, text and caller-drawn rows, one that waits for an archive, and one that asks a question.
#include <algorithm>
#include <optional>

#include "PauseMenu.h"
#include "Screens.h"
#include "SettingsRows.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

// how long a press can still be meant for what was on the screen before the dialog
constexpr double KEY_SECONDS = 1;
constexpr float QUESTION_PICTURE_HEIGHT = 210, QUESTION_PICTURE_GAP = 6;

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
        Dialog dialog = DrawDialogBox(app, Title, 560, bodyH + rowsH, false);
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

class UnpackingScreen : public Screen
{
public:
    UnpackingScreen(std::string name, std::function<void()> cancel) : Name(std::move(name)), Cancel(std::move(cancel)) {}

    const char* Id() const override { return UNPACKING_ID; }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }
    // the game boots once it's done
    bool IsWaiting() const override { return true; }
    bool Back(App&) override
    {
        Cancel();
        return true;
    }
    // also with a game running, whose place the new one takes
    bool OwnsMenuButton() const override { return true; }

    void Draw(App& app) override
    {
        const TerminalColors& c = app.Terminal();
        float padding = app.Px(DIALOG_PADDING), line = FontPx(app, app.Mono, MONO_14);
        float width = std::min(ImGui::GetWindowSize().x - 2 * padding, app.Px(480)) - 2 * padding;
        std::vector<std::string> name = WrapLines(app, app.Mono, MONO_14, Name, width, 3);
        Dialog dialog = DrawDialogBox(app, "Unpacking", 480, name.size() * line + app.Px(12) + FontPx(app, app.Mono, MONO_12), true);
        ImVec2 pos(dialog.Min.x + padding, dialog.Content.y);
        for (const std::string& text : name)
        {
            TextAt(app, app.Mono, MONO_14, pos, c.Text, text.c_str());
            pos.y += line;
        }
        TextAt(app, app.Mono, MONO_12, ImVec2(pos.x, pos.y + app.Px(6)), c.Dim, "The game starts when it's done");
        if (!OpenedAt)
            OpenedAt = app.Now();
        // the second A of a quick double press on Play is no cancel
        bool isByKey = !ImGui::IsMouseReleased(ImGuiMouseButton_Left);
        if (DialogButtons(app, dialog, {{"Cancel", true}}) == 0 && !(isByKey && app.Now() - *OpenedAt < KEY_SECONDS))
            Cancel();
    }

private:
    std::string Name;
    std::function<void()> Cancel;
    std::optional<double> OpenedAt;
};

class QuestionScreen : public Screen
{
public:
    explicit QuestionScreen(QuestionSpec spec) : Spec(std::move(spec)) {}

    const char* Id() const override { return Spec.Id.c_str(); }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }
    bool Back(App& app) override { return IsTooEarly(app); }

    void Draw(App& app) override
    {
        float padding = app.Px(DIALOG_PADDING), width = std::min(ImGui::GetWindowSize().x - 2 * padding, app.Px(560)) - 2 * padding;
        float height = TextSize(app, app.Mono, MONO_14, Spec.Body.c_str(), width).y + app.Px(8);
        float pictureHeight = Spec.DrawPicture ? app.Px(QUESTION_PICTURE_GAP + QUESTION_PICTURE_HEIGHT) : 0;
        Dialog dialog = DrawDialogBox(app, Spec.Title, 560, height + pictureHeight, true);
        TextAt(app, app.Mono, MONO_14, ImVec2(dialog.Min.x + padding, dialog.Content.y), app.Terminal().Text, Spec.Body.c_str(), width);
        if (Spec.DrawPicture)
            DrawPictureBox(app, ImVec2(dialog.Min.x + padding, dialog.Content.y + height + app.Px(QUESTION_PICTURE_GAP)), dialog.Bottom, width);
        if (!OpenedAt)
            OpenedAt = app.Now();
        int pressed = DialogButtons(app, dialog, {{Spec.Yes, Spec.IsYesDefault, Spec.IsYesDanger}, {Spec.No, !Spec.IsYesDefault}});
        if (pressed < 0 || IsTooEarly(app))
            return;
        // (closed screens are kept until the frame ends)
        app.Pop();
        if (pressed == 0)
            Spec.Accept(app);
        else if (Spec.Decline)
            Spec.Decline(app);
    }

private:
    // 4:3 as the slots' cards, and smaller in a low window, where the dialog ends sooner
    void DrawPictureBox(App& app, ImVec2 pos, float bottom, float maxWidth)
    {
        float height = std::min(bottom - pos.y, maxWidth * 3 / 4);
        if (height < app.Px(40))
            return;
        ImVec2 min = Snap(app, pos), max = Snap(app, ImVec2(pos.x + height * 4 / 3, pos.y + height));
        FillAt(ImGui::GetWindowDrawList(), min, max, app.Terminal().PictureEmpty);
        Spec.DrawPicture(app, min, max);
    }

    bool IsTooEarly(App& app) const { return Spec.IsUnasked && (!OpenedAt || app.Now() - *OpenedAt < KEY_SECONDS); }

    QuestionSpec Spec;
    std::optional<double> OpenedAt;
};

}

std::unique_ptr<Screen> MakeUnpackingScreen(const std::string& name, std::function<void()> cancel)
{
    return std::make_unique<UnpackingScreen>(name, std::move(cancel));
}

std::unique_ptr<Screen> MakeQuestionScreen(QuestionSpec spec)
{
    return std::make_unique<QuestionScreen>(std::move(spec));
}

std::unique_ptr<Screen> MakePanelScreen(const std::string& id, const std::string& title, const std::string& body, std::function<void(App&)> rows)
{
    return std::make_unique<PanelScreen>(id, title, body, std::move(rows));
}

std::unique_ptr<Screen> MakeReadOnlyScreen(const std::string& folder)
{
    return MakePanelScreen("read-only", "Settings won't be kept", "melonadeDS can't write to this folder:\n" + folder
        + "\n\nYour settings, game library and login are lost when you close the app. Move the folder to a place you can write to, "
          "such as Documents, and start the app again.", [](App& app)
    {
        if (PanelButtons(app, {{"OK", true}}) == 0)
            app.Pop();
    });
}

std::unique_ptr<Screen> MakeSaveFailedScreen(const std::string& file, std::function<void()> tryAgain, std::function<void()> leave)
{
    return MakePanelScreen(SAVE_FAILED_ID, "Your save isn't written", "melonadeDS can't write this file:\n" + file
        + "\n\nThe disk may be full or away, or the file read-only. Fix that and try again. If you stop now, what you saved in the game "
          "since the last good write is lost.", [tryAgain = std::move(tryAgain), leave = std::move(leave)](App& app)
    {
        int pressed = PanelButtons(app, {{"Stop anyway", false, true}, {"Try again", true}});
        if (pressed < 0)
            return;
        // (closed screens are kept until the frame ends)
        app.Pop();
        pressed == 0 ? leave() : tryAgain();
    });
}

}
