// Settings > Cheats' import, with a dialog that shows how far it is, the question before the imported cheats are deleted, and a GBA game's import.
#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "CheatScreens.h"
#include "PauseMenu.h"
#include "Screens.h"
#include "Settings.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "cheats/Cheats.h"

namespace Ui
{

namespace
{

constexpr size_t GAME_BYTES = 200, FOLDER_BYTES = 48;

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
    host.PickCheatFile(false, [ui](const std::string& path)
    {
        if (ui->GetHost().Cheats->StartImport(path))
            ui->Push(std::make_unique<ImportScreen>());
    });
}

void ImportGbaCheats(App& app, const Frontend::CheatRom& rom)
{
    App* ui = &app;
    app.GetHost().PickCheatFile(true, [ui, rom](const std::string& path)
    {
        using Frontend::GbaCheatImport;
        auto result = std::make_shared<GbaCheatImport>();
        ui->GetHost().Cheats->Change([result, path, rom](Frontend::CheatDb& db)
        {
            *result = Frontend::ImportGbaCheatFile(db, Frontend::PathFromUtf8(path), rom);
            return result->Outcome == GbaCheatImport::Kind::Done;
        }, [ui, result](bool)
        {
            switch (result->Outcome)
            {
            case GbaCheatImport::Kind::Done:
                ui->Toast("Imported " + std::to_string(result->Cheats) + (result->Cheats == 1 ? " cheat, " : " cheats, ") + std::to_string(result->Skipped) + " skipped");
                break;
            case GbaCheatImport::Kind::FolderExists:
                ui->Toast("A folder named \"" + OneLine(result->Folder, FOLDER_BYTES) + "\" exists already. Nothing was imported");
                break;
            case GbaCheatImport::Kind::Empty: ui->Toast("The file has no cheats"); break;
            case GbaCheatImport::Kind::Unsupported: ui->Toast("This cheat file is not supported. Use an mGBA .cheats or a libretro .cht file"); break;
            case GbaCheatImport::Kind::TooLarge: ui->Toast("The file is too large. The limits are 1 MiB, 1000 cheats and 8192 characters per line"); break;
            case GbaCheatImport::Kind::ReadFailed: ui->Toast("Could not read the file"); break;
            case GbaCheatImport::Kind::WriteFailed: ui->Toast("The cheat database can't be written"); break;
            }
        });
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
