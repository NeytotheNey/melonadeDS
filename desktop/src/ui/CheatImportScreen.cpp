// Settings > Cheats' import, with a dialog that shows how far it is, and the question before the imported cheats are deleted.
#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "CheatScreens.h"
#include "PauseMenu.h"
#include "Screens.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "cheats/Cheats.h"

namespace Ui
{

namespace
{

constexpr size_t GAME_BYTES = 200;

// closes itself when the import is over, whose result comes as a toast
class ImportScreen : public Screen
{
public:
    const char* Id() const override { return "cheats/import"; }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }
    bool IsWaiting() const override { return true; }

    void Draw(App& app) override
    {
        Frontend::Cheats& cheats = *app.GetHost().Cheats;
        Frontend::Cheats::ImportStatus status = cheats.GetImport();
        const TerminalColors& c = app.Terminal();
        float line = FontPx(app, app.Mono, MONO_14);
        Dialog dialog = DrawDialogBox(app, "Importing cheats", 480, line + app.Px(8 + 12 + 8), true);
        ImVec2 pos(dialog.Min.x + app.Px(DIALOG_PADDING), dialog.Content.y);
        float width = dialog.Max.x - dialog.Min.x - 2 * app.Px(DIALOG_PADDING);
        std::string game = status.Game.empty() ? "Starting" : OneLine(status.Game, GAME_BYTES);
        TextAt(app, app.Mono, MONO_14, pos, c.Text, Ellipsize(app, app.Mono, MONO_14, game, width).c_str());
        CellBarAt(app, ImVec2(pos.x, pos.y + line + app.Px(8)), width, std::clamp((int)(status.Progress * 100), 0, 100), 100, c.Selected, c.CellOff);
        int pressed = DialogButtons(app, dialog, {{"Cancel"}, {"Move to background", true}});
        if (pressed == 0)
            cheats.CancelImport();
        if (pressed == 1 || !status.IsRunning)
            app.Pop();
    }
};

}

void ImportCheats(App& app)
{
    Host& host = app.GetHost();
    if (host.Cheats->GetImport().IsRunning)
    {
        app.Push(std::make_unique<ImportScreen>());
        return;
    }
    App* ui = &app;
    host.PickCheatFile([ui](const std::string& path)
    {
        if (ui->GetHost().Cheats->StartImport(path))
            ui->Push(std::make_unique<ImportScreen>());
    });
}

void AskDeleteImportedCheats(App& app)
{
    if (app.GetHost().Cheats->GetImport().IsRunning)
    {
        app.Push(std::make_unique<ImportScreen>());
        return;
    }
    QuestionSpec question;
    question.Id = "cheats/delete-imported";
    question.Title = "Delete imported cheats";
    question.Body = "This deletes the cheats of the imported database. Cheats that you made stay.";
    question.Yes = "Delete";
    question.No = "Cancel";
    question.IsYesDanger = true;
    question.Accept = [](App& app)
    {
        auto result = std::make_shared<std::optional<bool>>();
        App* ui = &app;
        app.GetHost().Cheats->Change([result](Frontend::CheatDb& db)
        {
            *result = db.DeleteImported();
            return result->value_or(false);
        }, [ui, result](bool)
        {
            ui->Toast(!*result ? "Could not delete the imported cheats" : **result ? "Imported cheats deleted" : "There are no imported cheats to delete");
        });
    };
    app.Push(MakeQuestionScreen(std::move(question)));
}

}
