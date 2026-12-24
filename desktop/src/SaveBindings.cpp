#include "SaveBindings.h"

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
        if (session.IsRunning(romPath))
        {
            messenger.Post([done] { done(RestoreResult::GameRunning); });
            return;
        }
        session.RestoringGame = Library::NormalizePath(romPath);
        session.Backups.Run([&, find = session.BackedUpSaveFinder(romPath), backup, keep = session.SaveBackupsToKeep(), done]
        {
            // the settings or the drives may have changed since the list was read
            std::optional<fs::path> save = find();
            RestoreResult result = !save ? RestoreResult::Failed : *save != backup.Save ? RestoreResult::SaveMoved
                                                                                       : session.Backups.Restore(*save, backup.Name, keep);
            messenger.Post([&, done, result]
            {
                session.RestoringGame.clear();
                done(result);
            });
        });
    };
}

// The save states while the running game's save folder may be gone: none is written where its drive was, and none loaded over a waiting save.
void BindStates(Ui::Host& host, Ui::App& ui, GameSession& session, DesktopEventMessenger& messenger)
{
    host.SaveSlot = [&, save = std::move(host.SaveSlot)](int slot, std::function<void(bool)> done)
    {
        if (!session.Emu || !session.HasStatesInSaveFolder)
        {
            save(slot, std::move(done));
            return;
        }
        fs::path folder = session.Slots.StatePath(slot).parent_path();
        // an older state's folder was there when the game started; the save folder has its place on the drive
        std::string place = folder == session.Slots.NewStatesFolder() ? session.StatesPlace : "";
        session.Backups.Run([&, slot, save, done, folder, place, probe = session.Probe]() mutable
        {
            std::vector<std::any> answer = probe.Run({{PathToUtf8(folder), [folder, place]() -> std::any { return IsThere({folder, place}); }}}, SAVE_FOLDER_LIMIT);
            const bool* isThere = std::any_cast<bool>(&answer[0]);
            messenger.Post([slot, save, done, isOk = isThere && *isThere]
            {
                if (isOk)
                    save(slot, done);
                else
                {
                    fprintf(stderr, "slot %d: the save folder isn't there\n", slot);
                    done(false);
                }
            });
        });
    };
    // loading one writes the waiting save first, wherever that goes
    auto isHeldBack = [&]
    {
        if (!session.IsProgressAtRisk())
            return false;
        ui.Toast("Not while the drive of the game's save is gone");
        return true;
    };
    host.LoadSlot = [isHeldBack, load = std::move(host.LoadSlot)](int slot, std::function<void(bool)> done)
    {
        isHeldBack() ? done(false) : load(slot, std::move(done));
    };
    host.LoadRewind = [isHeldBack, load = std::move(host.LoadRewind)](int frame, std::function<void(bool)> done)
    {
        isHeldBack() ? done(false) : load(frame, std::move(done));
    };
}

// The player is told when the drive goes and before what the game saved is lost.
void BindLostFolder(Ui::Host& host, Ui::App& ui, GameSession& session)
{
    session.OnSaveFolder = [&](bool isLost)
    {
        // an open one shows by itself that the drive is back
        if (ui.HasScreen(Ui::SAVE_FOLDER_LOST_ID))
            return;
        if (isLost)
            ui.Push(Ui::MakeSaveFolderLost(session.SaveInUse(), [&] { return session.IsSaveFolderLost(); }));
        else
            ui.Toast("The drive is back: the game's save goes there again");
    };
    auto guard = [&](std::function<void()> stop)
    {
        return [&, stop = std::move(stop)]
        {
            if (!session.IsProgressAtRisk())
            {
                stop();
                return;
            }
            if (ui.HasScreen("save-at-risk"))
                return;
            auto keep = [&, stop]
            {
                session.KeepSave([&, stop](bool isKept)
                {
                    if (isKept)
                        stop();
                    else
                        ui.Toast("The copy can't be kept, so the game goes on");
                });
            };
            ui.Push(Ui::MakeProgressAtRisk(session.SaveInUse(), [&] { return session.IsProgressAtRisk(); }, keep, stop));
        };
    };
    host.QuitToStart = guard(std::move(host.QuitToStart));
    host.Quit = guard(std::move(host.Quit));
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
    BindStates(host, ui, session, messenger);
    BindLostFolder(host, ui, session);
    // in a later pass, once the menus the game started from are closed
    session.OnSaveNotice = [&](const std::string& text) { messenger.Post([&, text] { ui.Toast(text); }); };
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
        const GameSession::SaveQuestion question = std::move(*session.Question);
        session.Question.reset();
        ui.Push(Ui::MakeSaveQuestion(question.Search, question.Decision, session.SaveRecordOf(path), path, std::move(startAgain)));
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
