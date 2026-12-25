// A game's save backups, newest first, over its settings; a chosen one is restored once asked (the app's SaveBackupsUi.kt).
#include <algorithm>
#include <cstdio>
#include <memory>

#include "PauseMenu.h"
#include "SaveBackups.h"
#include "Screens.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

using Frontend::RestoreResult;
using Frontend::SaveBackup;

constexpr float WIDTH = 560;

const char* RestoredText(RestoreResult result)
{
    switch (result)
    {
    case RestoreResult::Restored: return "Backup restored";
    case RestoreResult::GameRunning: return "Close the game first to restore a backup";
    case RestoreResult::BackupFailed: return "Couldn't back up your current save, so nothing was restored";
    case RestoreResult::SaveMoved: return "The game's save is in another folder now. Open its backups again";
    case RestoreResult::Failed: break;
    }
    return "Couldn't restore the backup";
}

class SaveBackupsScreen : public Screen
{
public:
    explicit SaveBackupsScreen(std::string romPath) : RomPath(std::move(romPath)) {}

    const char* Id() const override { return "library/game-settings/save-backups"; }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }

    void Draw(App& app) override
    {
        if (!Listed)
            List(app);
        float padding = app.Px(DIALOG_PADDING), width = std::min(ImGui::GetWindowSize().x - 2 * padding, app.Px(WIDTH)) - 2 * padding;
        bool hasRows = Listed->IsDone && Listed->Backups && !Listed->Backups->empty();
        std::string message = !Listed->IsDone ? "Loading\xe2\x80\xa6" : !Listed->Backups ? "Couldn't read the backups"
            : "No backups yet. One is made when a game starts or when you load a save state, if those are on in Settings > Saves and rewind.";
        // from Close to the newest one
        if (hasRows && !HadRows)
            app.RefocusDefault();
        HadRows = hasRows;
        // the rows' height from the last frame (a guess on the first), the box no taller than the window
        float height = !hasRows ? TextSize(app, app.Mono, MONO_14, message.c_str(), width).y + app.Px(8) : RowsHeight > 0 ? RowsHeight : app.Px(240);
        Dialog dialog = DrawDialogBox(app, "Save backups", WIDTH, height, true);
        if (hasRows)
            DrawRows(app, dialog);
        else
            TextAt(app, app.Mono, MONO_14, ImVec2(dialog.Min.x + padding, dialog.Content.y), app.Terminal().Text, message.c_str(), width);
        if (DialogButtons(app, dialog, {{"Close", !hasRows}}) == 0)
            app.Pop();
    }

private:
    // shared with the read, which can end after the screen closed
    struct Listing
    {
        bool IsDone = false;
        std::optional<std::vector<SaveBackup>> Backups;
    };

    void List(App& app)
    {
        Listed = std::make_shared<Listing>();
        app.GetHost().ListSaveBackups(RomPath, [weak = std::weak_ptr(Listed)](std::optional<std::vector<SaveBackup>> backups)
        {
            std::shared_ptr<Listing> listing = weak.lock();
            if (!listing)
                return;
            printf("ui: %zu save backups%s\n", backups ? backups->size() : 0, backups ? "" : " (not read)");
            fflush(stdout);
            listing->Backups = std::move(backups);
            listing->IsDone = true;
        });
    }

    void DrawRows(App& app, const Dialog& dialog)
    {
        ImGui::SetCursorScreenPos(dialog.Content);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##backups", ImVec2(dialog.ContentWidth, std::max(dialog.Bottom - dialog.Content.y, 1.f)), ImGuiChildFlags_NavFlattened);
        float top = ImGui::GetCursorPosY();
        for (size_t i = 0; i < Listed->Backups->size(); i++)
        {
            const SaveBackup& backup = (*Listed->Backups)[i];
            if (DetailRow(app, backup.Name.c_str(), 0, Frontend::BackupTimeText(backup.Shown).c_str(), Frontend::BackupSizeText(backup.Size).c_str(),
                    i == 0))
                AskRestore(app, backup);
        }
        RowsHeight = ImGui::GetCursorPosY() - top;
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }

    void AskRestore(App& app, const SaveBackup& backup)
    {
        QuestionSpec question;
        question.Id = "library/game-settings/save-backups/restore";
        question.Title = "Restore this backup?";
        question.Body = "The save from " + Frontend::BackupTimeText(backup.Shown)
            + " replaces your current one. Your current save will be backed up first.";
        question.Yes = "Restore";
        question.No = "Cancel";
        question.Accept = [romPath = RomPath, backup](App& app)
        {
            // the list too
            app.Pop();
            app.GetHost().RestoreSaveBackup(romPath, backup, [ui = &app](RestoreResult result) { ui->Toast(RestoredText(result)); });
        };
        app.Push(MakeQuestionScreen(std::move(question)));
    }

    std::string RomPath;
    std::shared_ptr<Listing> Listed;
    float RowsHeight = 0;
    bool HadRows = false;
};

}

std::unique_ptr<Screen> MakeSaveBackupsScreen(const std::string& romPath)
{
    return std::make_unique<SaveBackupsScreen>(romPath);
}

}
