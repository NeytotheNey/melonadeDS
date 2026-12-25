// The dialogs about a game's save: which one to use, and that it can't be reached.
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <memory>
#include <string>
#include <utility>

#include "PauseMenu.h"
#include "PosixCompat.h"
#include "SaveBackupNames.h"
#include "SaveLocations.h"
#include "Screens.h"
#include "Settings.h"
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
    auto contentOf = [&](const SaveDecision::Choice& choice)
    {
        return choice.IsWaiting ? search.Waiting[choice.Index].Content : search.Saves[choice.Index].Content;
    };
    bool isOneSize = std::all_of(decision.Choices.begin(), decision.Choices.end(),
        [&](const SaveDecision::Choice& choice) { return contentOf(choice).Size == contentOf(decision.Choices[0]).Size; });
    std::vector<SaveRow> rows;
    for (const SaveDecision::Choice& choice : decision.Choices)
    {
        const std::string size = isOneSize ? "" : ", " + Frontend::BackupSizeText(contentOf(choice).Size);
        if (choice.IsMoved)
        {
            const FoundSave& there = search.Saves[0];
            rows.push_back({"Put the kept save " + std::string(Frontend::PlaceText(there.Where)), ShortFolder(there.Id.File) + (there.Content.Size
                ? ". The save there, from " + DateText(there.Time) + ", becomes one of the newest " + std::to_string(search.Keep) + " save backups"
                : ". There's no save yet")});
            continue;
        }
        if (choice.IsWaiting)
        {
            const Frontend::WaitingSave& waiting = search.Waiting[choice.Index];
            const char* detail = waiting.OtherRom.empty() ? "What the game saved last here, kept by the app" : "Kept by the app, but it may be another game's";
            rows.push_back({DateText(waiting.Time), detail + size});
            continue;
        }
        const FoundSave& save = search.Saves[choice.Index];
        std::string place = Frontend::PlaceText(save.Where), detail = (char)toupper((unsigned char)place[0]) + place.substr(1);
        if (own && save.Is(own->Used))
            detail += ", used last";
        detail += size;
        if (!Frontend::PossibleOwner(search, own, save).empty())
            detail += ", but it may be another game's";
        if (save.IsOtherSpelling)
            detail += Frontend::SharesSaveName(save.Id.File, search.Rom) ? ", with other capitals" : ", with another name";
        rows.push_back({DateText(save.Time), detail + ": " + ShortFolder(save.Id.File)});
    }
    return rows;
}

// Tells whether the save got to its folder while it's open.
class SaveWaitsScreen : public Screen
{
public:
    SaveWaitsScreen(std::string save, std::function<bool()> isWaiting) : Save(std::move(save)), IsStillWaiting(std::move(isWaiting)) {}

    const char* Id() const override { return SAVE_WAITS_ID; }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }
    bool IsWaiting() const override { return true; }

    void Draw(App& app) override
    {
        const bool isWaiting = IsStillWaiting();
        std::string body = isWaiting ? "Its folder is gone, or it can't be written there. What the game saves is kept by the app and goes there by itself "
            "later, also after you quit. Save states there can't be reached meanwhile.\n\n" + Save : "Everything the game saved is there:\n\n" + Save;
        float padding = app.Px(DIALOG_PADDING), width = std::min(ImGui::GetWindowSize().x - 2 * padding, app.Px(WIDTH)) - 2 * padding;
        float height = TextSize(app, app.Mono, MONO_14, body.c_str(), width).y + app.Px(8);
        Dialog dialog = DrawDialogBox(app, isWaiting ? "The save can't be reached" : "The save is back in its folder", WIDTH, height, true);
        TextAt(app, app.Mono, MONO_14, ImVec2(dialog.Min.x + padding, dialog.Content.y), app.Terminal().Text, body.c_str(), width);
        if (DialogButtons(app, dialog, {{isWaiting ? "Play on" : "Close", true}}) == 0)
            app.Pop();
    }

private:
    std::string Save;
    std::function<bool()> IsStillWaiting;
};

// One save that waits, and the way out for it when its own folder is no good anymore.
class WaitingSaveScreen : public Screen
{
public:
    WaitingSaveScreen(Frontend::WaitingGame game, std::function<void()> onPut) : Game(std::move(game)), OnPut(std::move(onPut)) {}

    const char* Id() const override { return "settings/saves/waiting"; }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }

    void Draw(App& app) override
    {
        Host& host = app.GetHost();
        if (!Plan)
        {
            Plan = std::make_shared<std::optional<Frontend::PutPlan>>();
            if (!Game.IsDamaged && !Game.IsBusy && host.PlanWaitingSave)
                host.PlanWaitingSave(Game, [weak = std::weak_ptr(Plan)](Frontend::PutPlan plan)
                {
                    printf("ui: the waiting save can%s go to \"%s\"\n", plan.Problem.empty() ? "" : "'t", plan.Target.File.c_str());
                    fflush(stdout);
                    if (auto known = weak.lock())
                        *known = std::move(plan);
                });
        }
        const bool canPut = *Plan && (*Plan)->Problem.empty();
        const std::string title = Game.IsDamaged ? "A save of an unknown game" : Frontend::PathToUtf8(Frontend::PathFromUtf8(Game.Rom).stem());
        const std::string body = BodyText(host.Settings->GetInt("save_backups_to_keep", Frontend::SAVE_BACKUPS_KEPT));
        float padding = app.Px(DIALOG_PADDING), width = std::min(ImGui::GetWindowSize().x - 2 * padding, app.Px(WIDTH)) - 2 * padding;
        Dialog dialog = DrawDialogBox(app, title, WIDTH, TextSize(app, app.Mono, MONO_14, body.c_str(), width).y + app.Px(8), true);
        TextAt(app, app.Mono, MONO_14, ImVec2(dialog.Min.x + padding, dialog.Content.y), app.Terminal().Text, body.c_str(), width);
        // (Close is first, so the focus stays when the other one comes)
        const int pressed = canPut ? DialogButtons(app, dialog, {{"Close", true}, {"Put it there"}}) : DialogButtons(app, dialog, {{"Close", true}});
        if (pressed == 1)
            Put(app);
        if (pressed >= 0)
            app.Pop();
    }

private:
    std::string BodyText(int keep) const
    {
        const std::string folder = "\n\n" + Frontend::PathToUtf8(Game.Folder);
        if (Game.IsDamaged)
            return "The app keeps a save, but the file that says whose it is can't be read. The save is \"waiting.data\" or the .sav file in this folder:" + folder;
        if (Game.IsBusy)
            return "Another window of the app or another program is using this kept save now. Open this page again later." + folder;
        std::string text = "The app keeps the last save of this game, from " + DateText(Game.Time) + ". It belongs here:\n\n" + Game.Target.File + "\n\n";
        text += Game.IsRomThere ? "Once that folder can be reached, the next start of the game puts it there, or asks if something else changed the save."
            : "The game's ROM isn't where it was, or its drive is away. With another name or in another folder, the app may not know the game again:\n\n" + Game.Rom;
        if (!*Plan)
            return text + "\n\nLooking for where else it can go...";
        const Frontend::PutPlan& plan = **Plan;
        if (!plan.Problem.empty())
            return text + "\n\nThe app can't put it into the place the settings name now: " + plan.Problem;
        text += plan.Target.Is(Game.Target) ? "\n\nThe app can also put it there now." : "\n\nOr the app puts it here now, and the game goes on with it there:\n\n" + plan.Target.File;
        if (plan.There.Size > 0)
            text += "\n\nThe save that's there, from " + DateText(plan.Time) + ", is replaced. It's kept as one of the newest "
                + std::to_string(std::max(keep, Frontend::MIN_SAVE_BACKUPS_KEPT)) + " save backups.";
        return text;
    }

    void Put(App& app)
    {
        app.GetHost().PutWaitingSave(Game, **Plan, [ui = &app, onPut = OnPut](const std::string& error)
        {
            if (error.empty())
            {
                onPut();
                ui->Toast("The save is there now");
                return;
            }
            QuestionSpec why;
            why.Id = "settings/saves/not-put";
            why.Title = "The save isn't there";
            why.Body = error;
            why.No = "Close";
            ui->Push(MakeQuestionScreen(std::move(why)));
        });
    }

    Frontend::WaitingGame Game;
    std::function<void()> OnPut;
    // shared with the look, which can end after the screen closed
    std::shared_ptr<std::optional<Frontend::PutPlan>> Plan;
};

class SaveSearchScreen : public Screen
{
public:
    explicit SaveSearchScreen(std::function<void()> cancel) : Cancel(std::move(cancel)) {}

    const char* Id() const override { return SAVE_SEARCH_ID; }
    bool Overlay() const override { return true; }
    bool IsDialog() const override { return true; }
    bool IsWaiting() const override { return true; }
    bool Back(App&) override
    {
        Cancel();
        return true;
    }

    void Draw(App& app) override
    {
        const char* text = "Its folder doesn't answer yet. A sleeping drive or a network can take a while.";
        float padding = app.Px(DIALOG_PADDING), width = std::min(ImGui::GetWindowSize().x - 2 * padding, app.Px(WIDTH)) - 2 * padding;
        Dialog dialog = DrawDialogBox(app, "Looking for the save", WIDTH, TextSize(app, app.Mono, MONO_14, text, width).y + app.Px(8), true);
        TextAt(app, app.Mono, MONO_14, ImVec2(dialog.Min.x + padding, dialog.Content.y), app.Terminal().Text, text, width);
        if (DialogButtons(app, dialog, {{"Cancel", true}}) == 0)
            Cancel();
    }

private:
    std::function<void()> Cancel;
};

}

std::unique_ptr<Screen> MakeSaveQuestion(std::shared_ptr<const Frontend::StartFiles> files, const std::optional<Frontend::SaveRecord>& own,
    const std::string& romPath, std::function<void(const Frontend::SaveAnswer& answer)> picked)
{
    const SaveDecision& decision = files->Plan.Save;
    std::string body = decision.Error;
    if (decision.Reason != Frontend::AskReason::Waiting && (!decision.Choices.empty() || decision.OffersNew))
        body += "\n\nThe app keeps to your choice until another save turns up.";
    auto rows = [files, rows = RowsOf(files->Search, decision, own), romPath, picked = std::move(picked)](App& app)
    {
        const SaveDecision& decision = files->Plan.Save;
        auto pick = [&](Frontend::SaveAnswer answer)
        {
            answer.Seen = decision.Seen;
            auto start = picked;
            app.Pop();
            start(answer);
        };
        for (size_t i = 0; i < rows.size(); i++)
        {
            std::string id = "##save" + std::to_string(i);
            if (!DetailRow(app, id.c_str(), 0, rows[i].Title.c_str(), rows[i].Detail.c_str(), (int)i == decision.Preselected))
                continue;
            const SaveDecision::Choice& choice = decision.Choices[i];
            Frontend::SaveAnswer answer;
            answer.IsMoved = choice.IsMoved;
            if (choice.IsWaiting)
                answer.Waiting = files->Search.Waiting[choice.Index].Folder;
            else
                answer.Picked = files->Search.Saves[choice.Index].Id;
            return pick(answer);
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

std::unique_ptr<Screen> MakeSaveWaits(const std::string& save, std::function<bool()> isWaiting)
{
    return std::make_unique<SaveWaitsScreen>(save, std::move(isWaiting));
}

std::unique_ptr<Screen> MakeWaitingSave(const Frontend::WaitingGame& game, std::function<void()> onPut)
{
    return std::make_unique<WaitingSaveScreen>(game, std::move(onPut));
}

std::unique_ptr<Screen> MakeSaveSearchScreen(std::function<void()> cancel)
{
    return std::make_unique<SaveSearchScreen>(std::move(cancel));
}

}
