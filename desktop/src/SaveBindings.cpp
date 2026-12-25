#include "SaveBindings.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "DesktopEventMessenger.h"
#include "GameSession.h"
#include "Library.h"
#include "SaveLocations.h"
#include "Settings.h"
#include "ui/Host.h"
#include "ui/PauseMenu.h"
#include "ui/Screens.h"
#include "ui/Ui.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

void BindBackups(Ui::Host& host, GameSession& session, DesktopEventMessenger& messenger)
{
    host.ListSaveBackups = [&](const std::string& romPath, auto done)
    {
        session.Backups.Run([&, find = session.BackedUpSaveFinder(romPath), done]
        {
            std::optional<fs::path> save = find();
            messenger.Post([done, backups = save ? session.Backups.List(*save) : std::nullopt] { done(backups); });
        });
    };
    host.RestoreSaveBackup = [&](const std::string& romPath, const SaveBackup& backup, auto done)
    {
        // whichever of its places the backup is from
        if (session.IsRunning(romPath) || session.StartingGame == Library::NormalizePath(romPath))
        {
            messenger.Post([done] { done(RestoreResult::GameRunning); });
            return;
        }
        // (one at a time, or the first one's end would let the other's game start)
        if (!session.RestoringGame.empty())
        {
            messenger.Post([done] { done(RestoreResult::Failed); });
            return;
        }
        session.RestoringGame = Library::NormalizePath(romPath);
        session.Backups.Run([&, find = session.BackedUpSaveFinder(romPath), backup, keep = session.SaveBackupsToKeep(), profile = host.Settings->Dir(), done]
        {
            // the settings or the drives may have changed since the list was read
            std::optional<fs::path> save = find();
            RestoreResult result = !save ? RestoreResult::Failed : *save != backup.Save ? RestoreResult::SaveMoved
                : !AskBeforeReplacing(profile, *save) ? RestoreResult::Failed : session.Backups.Restore(*save, backup.Name, keep);
            std::vector<KnownSave> restored;
            if (std::optional<std::string> data = result == RestoreResult::Restored ? SaveFiles::Read(*save) : std::nullopt)
                restored.push_back({{PathToUtf8(*save), ""}, ContentOf(*data)});
            messenger.Post([&, done, result, restored]
            {
                session.NoteSaves(restored);
                session.RestoringGame.clear();
                done(result);
            });
        });
    };
}

// The save states while their folder may be gone: none is written where its drive was, and the UI doesn't wait for it.
void BindStates(Ui::Host& host, GameSession& session, DesktopEventMessenger& messenger)
{
    host.SaveSlot = [&, save = std::move(host.SaveSlot)](int slot, std::function<void(bool)> done)
    {
        if (!session.Emu || session.StatesFolder.Path.empty())
        {
            save(slot, std::move(done));
            return;
        }
        if (session.Slots.IsAway(slot))
        {
            fprintf(stderr, "slot %d: its folder isn't there\n", slot);
            done(false);
            return;
        }
        fs::path folder = session.Slots.StatePath(slot).parent_path();
        // an older state's folder was there when the game started; the save folder has its place on the drive
        SaveFolder target {folder, folder == session.StatesFolder.Path ? session.StatesFolder.Place : ""};
        session.Backups.Run([&, slot, save, done, target, probe = session.Probe]() mutable
        {
            std::vector<std::any> answer = probe.Run({{PathToUtf8(target.Path), [target]() -> std::any { return IsThere(target); }}},
                std::chrono::seconds(2));
            const bool* isThere = std::any_cast<bool>(&answer[0]);
            messenger.Post([slot, save, done, isOk = isThere && *isThere]
            {
                if (isOk)
                    save(slot, done);
                else
                {
                    fprintf(stderr, "slot %d: its folder isn't there\n", slot);
                    done(false);
                }
            });
        });
    };
}

// The player is told when the save can't get to its folder; what the game saves is in the profile meanwhile.
void BindSaveTrouble(Ui::App& ui, GameSession& session)
{
    using Trouble = SaveKeeper::Trouble;
    session.OnSaveTrouble = [&](Trouble trouble)
    {
        if (trouble == Trouble::Changed)
        {
            Ui::QuestionSpec question;
            question.Id = "save-changed";
            question.Title = "Something else changed the save";
            question.Body = "The game goes on, and what it saves is kept by the app. Should it replace the other one, which goes to the save backups? "
                "Otherwise the next start of the game asks.\n\n" + session.SaveInUse();
            question.Yes = "Replace";
            question.No = "Ask at the next start";
            question.Accept = [&session](Ui::App&) { session.Keeper().Overwrite(); };
            ui.Push(Ui::MakeQuestionScreen(std::move(question)));
            return;
        }
        // an open one shows by itself that it's over
        if (ui.HasScreen(Ui::SAVE_WAITS_ID))
            return;
        if (trouble == Trouble::None)
            ui.Toast("The game's save is in its folder again");
        else
            ui.Push(Ui::MakeSaveWaits(session.SaveInUse(), [&] { return session.Emu && session.Keeper().State() != Trouble::None; }));
    };
}

// The saves that wait in the profile: their list, and the player's own way out for one whose folder is no good anymore.
void BindWaitingSaves(Ui::Host& host, GameSession& session, DesktopEventMessenger& messenger)
{
    host.ListWaitingSaves = [&](auto done)
    {
        session.Backups.Run([&, done, profile = host.Settings->Dir(), probe = session.Probe, playing = session.Keeper().Folder()]() mutable
        {
            messenger.Post([done, games = ListWaitingGames(profile, probe, playing)] { done(games); });
        });
    };
    host.PlanWaitingSave = [&](const WaitingGame& game, auto done)
    {
        SaveQuery query = session.SaveQueryOf(game.Rom);
        // (so its folder is looked at as well, and the search isn't cut short with no folder set)
        WaitingSave waiting;
        waiting.Folder = game.Folder;
        waiting.Target = game.Target;
        query.Waiting = {waiting};
        session.Backups.Run([&, done, query, probe = session.Probe]() mutable
        {
            const SaveSearch search = SearchSaves(query, probe);
            PutPlan plan = PlanPut(search, query.Own);
            if (plan.Where == SavePlace::Beside && (search.RomSize == 0 || !plan.Problem.empty()))
                plan.Problem = "new saves go beside the ROM, and this game's ROM can't be found. Pick a save folder first.";
            messenger.Post([done, plan] { done(plan); });
        });
    };
    host.PutWaitingSave = [&](const WaitingGame& game, const PutPlan& plan, auto done)
    {
        const std::string rom = Library::NormalizePath(game.Rom);
        const bool isInPlay = session.IsRunning(game.Rom) || session.StartingGame == rom || (session.Emu && session.SaveInUse() == plan.Target.File);
        if (isInPlay || !session.RestoringGame.empty())
        {
            messenger.Post([done, isInPlay] { done(isInPlay ? "The game is running or starting. End it first, so its save can be replaced."
                : "Another save is being put into its place. Try again in a moment."); });
            return;
        }
        // no start of the game meanwhile
        session.RestoringGame = rom;
        session.Backups.Run([&, game, plan, done, keep = session.SaveBackupsToKeep(), probe = session.Probe]() mutable
        {
            const PutResult result = Frontend::PutWaitingSave(game.Folder, plan, keep, probe);
            messenger.Post([&, game, plan, done, result]
            {
                session.RestoringGame.clear();
                if (result.Error.empty())
                    session.NotePut(game.Rom, game.Target, {plan.Target, result.Content});
                done(result.Error);
            });
        });
    };
}

// what a changed folder setting means for the saves there are
void OnFolderSetting(Ui::Host& host, Ui::App& ui, GameSession& session, const std::string& key, const SaveSettings& before)
{
    const SaveSettings now = SaveSettings::Read(*host.Settings);
    if (key == "sram_dir" && !before.Folder.Path.empty() && !IsSameFolder(before.Folder, now.Folder))
        ui.Toast("Games go on with their last save, and ask about another");
    if (key != EARLIER_SAVE_FOLDERS_KEY)
        return;
    std::vector<SaveFolder> forgotten;
    for (const SaveFolder& folder : before.Earlier)
    {
        if (!IsSameFolder(folder, now.Folder))
            forgotten.push_back(folder);
    }
    session.ForgetSavesIn(forgotten);
}

}

void BindSaves(Ui::Host& host, Ui::App& ui, GameSession& session, DesktopEventMessenger& messenger)
{
    BindBackups(host, session, messenger);
    BindStates(host, session, messenger);
    BindSaveTrouble(ui, session);
    session.OnSlotsChanged = [&] { ui.SlotsChanged(); };
    BindWaitingSaves(host, session, messenger);
    // in a later pass, once the menus the game started from are closed; long enough to read
    session.OnSaveNotice = [&](const std::string& text)
    {
        messenger.Post([&, text] { ui.Toast(text, std::chrono::milliseconds(2500 + 50 * text.size())); });
    };
    session.OnSaveLost = [&](const std::string& title, const std::string& text)
    {
        messenger.Post([&, title, text]
        {
            Ui::QuestionSpec lost;
            lost.Id = "save-lost";
            lost.Title = title;
            lost.Body = text;
            lost.No = "Close";
            ui.Push(Ui::MakeQuestionScreen(std::move(lost)));
        });
    };
    host.ChangeSetting = [&, change = std::move(host.ChangeSetting)](const std::string& key, const picojson::value& value)
    {
        const SaveSettings before = SaveSettings::Read(*host.Settings);
        // before the change, so no crash between the two loses the old folder
        if (key == "sram_dir")
            RememberSaveFolder(*host.Settings, value.is<std::string>() ? value.get<std::string>() : "");
        bool isLive = change(key, value);
        if (key.rfind("save_backup", 0) == 0)
            session.ApplySaveBackupSettings();
        OnFolderSetting(host, ui, session, key, before);
        // a running game keeps its save and its states' folders
        return isLive && key != "use_rom_dir" && key != "sram_dir" && key != "save_state_location";
    };
}

void ShowRefusedStart(Ui::App& ui, GameSession& session, const std::string& path, std::function<void(const SaveAnswer& answer)> startAgain)
{
    if (session.Question)
    {
        std::shared_ptr<const StartFiles> files = std::exchange(session.Question, nullptr);
        ui.Push(Ui::MakeSaveQuestion(files, session.SaveRecordOf(path), path, std::move(startAgain)));
        return;
    }
    if (session.BootError.empty())
    {
        ui.Toast("Couldn't open " + PathToUtf8(PathFromUtf8(path).filename()));
        return;
    }
    Ui::QuestionSpec refusal;
    refusal.Id = "start-refused";
    refusal.Title = "The game can't start";
    refusal.Body = session.BootError;
    refusal.No = "Close";
    ui.Push(Ui::MakeQuestionScreen(std::move(refusal)));
}

}
