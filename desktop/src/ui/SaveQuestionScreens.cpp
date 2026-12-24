// The questions about a game's save: which one to use, and what to do while its drive is gone.
#include <algorithm>
#include <ctime>
#include <memory>
#include <string>
#include <utility>

#include "PauseMenu.h"
#include "PosixCompat.h"
#include "SaveBackupNames.h"
#include "SaveSearch.h"
#include "Screens.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

using Frontend::FoundSave;
using Frontend::SaveDecision;
using Frontend::SaveSearch;

constexpr float WIDTH = 560;

std::string DateText(int64_t when)
{
    time_t time = (time_t)when;
    tm local {};
    if (localtime_s(&local, &time) != 0)
        return "No date";
    char text[64];
    strftime(text, sizeof(text), "%b %d, %Y, %I:%M %p", &local);
    return text;
}

// the folder of [file], without its start when it's long, as its end tells the saves apart
std::string ShortFolder(const std::string& file)
{
    constexpr size_t MAX_BYTES = 40;
    std::string folder = file.substr(0, std::max<size_t>(file.find_last_of("/\\"), 1));
    if (folder.size() <= MAX_BYTES)
        return folder;
    size_t start = folder.size() - MAX_BYTES;
    // not in the middle of a character
    while (start < folder.size() && ((unsigned char)folder[start] & 0xC0) == 0x80)
        start++;
    return "\xe2\x80\xa6" + folder.substr(start);
}

struct SaveRow { std::string Title, Detail; };

std::vector<SaveRow> RowsOf(const SaveSearch& search, const SaveDecision& decision, const std::optional<Frontend::SaveRecord>& own)
{
    bool isOneSize = std::all_of(decision.Choices.begin(), decision.Choices.end(),
        [&](size_t choice) { return search.Saves[choice].Size == search.Saves[decision.Choices[0]].Size; });
    std::vector<SaveRow> rows;
    for (size_t i = 0; i < decision.Choices.size(); i++)
    {
        const FoundSave& save = search.Saves[decision.Choices[i]];
        std::string place = Frontend::PlaceText(save.Where), detail = (char)toupper((unsigned char)place[0]) + place.substr(1);
        if (save.Where == Frontend::SavePlace::Kept)
            detail += " when the drive was gone";
        if (own && own->Used.Is(save.Id))
            detail += ", used last";
        if (!isOneSize)
            detail += ", " + Frontend::BackupSizeText(save.Size);
        if (!Frontend::PossibleOwner(search, own, save).empty())
            detail += ", but it may be another game's";
        if (save.IsOtherSpelling)
            detail += ", with other capitals";
        detail += ": " + ShortFolder(save.Id.File);
        rows.push_back({DateText(save.Time), detail});
    }
    return rows;
}

// Tells whether the save's folder is back while it's open.
class SaveFolderScreen : public Screen
{
public:
    SaveFolderScreen(std::string save, std::function<bool()> isLost) : Save(std::move(save)), IsLost(std::move(isLost)) {}

    const char* Id() const override { return SAVE_FOLDER_LOST_ID; }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }
    bool IsWaiting() const override { return true; }

    void Draw(App& app) override
    {
        const bool isLost = IsLost();
        std::string body = isLost ? "Connect the drive again. Until then, what the game saves is only in memory, and it's written by itself once the drive is "
            "back. Save states can't be saved there either.\n\n" + Save : "The game's save goes there again:\n\n" + Save;
        float padding = app.Px(DIALOG_PADDING), width = std::min(ImGui::GetWindowSize().x - 2 * padding, app.Px(WIDTH)) - 2 * padding;
        float height = TextSize(app, app.Mono, MONO_14, body.c_str(), width).y + app.Px(8);
        Dialog dialog = DrawDialogBox(app, isLost ? "The save's drive is gone" : "The drive is back", WIDTH, height, true);
        TextAt(app, app.Mono, MONO_14, ImVec2(dialog.Min.x + padding, dialog.Content.y), app.Terminal().Text, body.c_str(), width);
        if (DialogButtons(app, dialog, {{isLost ? "Play on" : "Close", true}}) == 0)
            app.Pop();
    }

private:
    std::string Save;
    std::function<bool()> IsLost;
};

}

std::unique_ptr<Screen> MakeSaveQuestion(std::shared_ptr<const SaveSearch> search, const SaveDecision& decision,
    const std::optional<Frontend::SaveRecord>& own, const std::string& romPath, std::function<void(const Frontend::SaveAnswer& answer)> picked)
{
    std::string body = decision.Error;
    if (!decision.Choices.empty() || decision.OffersNew)
        body += "\n\nThe app keeps to your choice until another save turns up.";
    auto rows = [search, decision, rows = RowsOf(*search, decision, own), romPath, picked = std::move(picked)](App& app)
    {
        auto pick = [&](const Frontend::SaveId& save)
        {
            Frontend::SaveAnswer answer {save, decision.Seen};
            auto start = picked;
            app.Pop();
            start(answer);
        };
        for (size_t i = 0; i < rows.size(); i++)
        {
            std::string id = "##save" + std::to_string(i);
            if (DetailRow(app, id.c_str(), 0, rows[i].Title.c_str(), rows[i].Detail.c_str(), (int)i == decision.Preselected))
                return pick(search->Saves[decision.Choices[i]].Id);
        }
        if (decision.OffersBackups && DetailRow(app, "##backups", 0, "Save backups", "Pick one to restore, then start the game again"))
        {
            app.Pop();
            app.Push(MakeSaveBackupsScreen(romPath));
            return;
        }
        if (decision.OffersNew && DetailRow(app, "##new", 0, "Start with a new save", "The other saves stay as they are"))
            return pick({});
        if (DetailRow(app, "##dont", 0, "Don't start", nullptr, decision.Preselected < 0))
            app.Pop();
    };
    return MakePanelScreen("save-question", decision.Choices.size() > 1 ? "Which save?" : "Start this game?", body, std::move(rows));
}

std::unique_ptr<Screen> MakeSaveFolderLost(const std::string& save, std::function<bool()> isLost)
{
    return std::make_unique<SaveFolderScreen>(save, std::move(isLost));
}

std::unique_ptr<Screen> MakeProgressAtRisk(const std::string& save, std::function<bool()> isAtRisk, std::function<void()> keep, std::function<void()> stop)
{
    auto rows = [isAtRisk = std::move(isAtRisk), keep = std::move(keep), stop = std::move(stop)](App& app)
    {
        // written meanwhile: nothing is lost by stopping
        const bool isWritten = !isAtRisk();
        auto then = [&](const std::function<void()>& what)
        {
            auto next = what;
            app.Pop();
            next();
        };
        if (DetailRow(app, "##wait", 0, "Play on", isWritten ? nullptr : "Connect the drive, and the save is written by itself", true))
            app.Pop();
        else if (!isWritten && DetailRow(app, "##keep", 0, "Keep a copy and stop", "In the app's own folder. The next start of the game offers it"))
            then(keep);
        else if (DetailRow(app, "##stop", 0, isWritten ? "Stop now" : "Stop without saving", isWritten ? "The drive is back, and the save is written"
                : "What the game saved since the drive went is lost"))
            then(stop);
    };
    return MakePanelScreen("save-at-risk", "The game's save isn't written yet", "The drive of its save is gone, so what the game saved is only in memory:\n\n"
        + save, std::move(rows));
}

}
