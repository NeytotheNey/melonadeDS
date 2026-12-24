#include "SaveBindings.h"

#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "DesktopEventMessenger.h"
#include "GameSession.h"
#include "SaveLocations.h"
#include "Settings.h"
#include "ui/Host.h"
#include "ui/PauseMenu.h"
#include "ui/Ui.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// The save a game's backups are of: the one in use or, with none, the first place's that has backups; none when the save can't be told.
std::optional<fs::path> FindBackedUpSave(const std::function<SaveLocation()>& find, const SaveBackups& backups)
{
    SaveLocation save = find();
    if (!save.Error.empty())
    {
        fprintf(stderr, "save backup: %s (%s)\n", save.Error.c_str(), save.Log.c_str());
        return std::nullopt;
    }
    if (save.IsNew)
    {
        for (const fs::path& place : save.Places)
        {
            std::optional<std::vector<SaveBackup>> list = backups.List(place);
            if (list && !list->empty())
                return place;
        }
    }
    return save.File;
}

}

void BindSaves(Ui::Host& host, Ui::App& ui, GameSession& session, DesktopEventMessenger& messenger)
{
    host.ListSaveBackups = [&](const std::string& romPath, auto done)
    {
        session.Backups.Run([&, find = session.SaveFinder(romPath), done]
        {
            std::optional<fs::path> save = FindBackedUpSave(find, session.Backups);
            messenger.Post([done, backups = save ? session.Backups.List(*save) : std::nullopt] { done(backups); });
        });
    };
    host.RestoreSaveBackup = [&](const std::string& romPath, const SaveBackup& backup, auto done)
    {
        session.Backups.Run([&, find = session.SaveFinder(romPath), backup, keep = session.SaveBackupsToKeep(), done]
        {
            // the settings or the drives may have changed since the list was read
            std::optional<fs::path> save = FindBackedUpSave(find, session.Backups);
            RestoreResult result = !save ? RestoreResult::Failed : *save != backup.Save ? RestoreResult::SaveMoved
                                                                                       : session.Backups.Restore(*save, backup.Name, keep);
            messenger.Post([done, result] { done(result); });
        });
    };
    // in a later pass, once the menus the game started from are closed
    session.OnSaveNotice = [&](const std::string& text) { messenger.Post([&, text] { ui.Toast(text); }); };
    host.SaveSlot = [&, save = std::move(host.SaveSlot)](int slot, std::function<void(bool)> done)
    {
        std::error_code error;
        // writing a state makes its folder, which must not happen where the save folder's drive was
        if (session.Emu && session.HasStatesInSaveFolder && !fs::is_directory(session.Slots.StatePath(slot).parent_path(), error))
        {
            fprintf(stderr, "slot %d: the save folder isn't there\n", slot);
            done(false);
            return;
        }
        save(slot, std::move(done));
    };
    host.ChangeSetting = [&, change = std::move(host.ChangeSetting)](const std::string& key, const picojson::value& value)
    {
        fs::path oldFolder = SaveSettings::Read(*host.Settings).Folder.Path;
        // before the change, so no crash between the two loses the old folder
        if (key == "sram_dir")
            RememberSaveFolder(*host.Settings, value.is<std::string>() ? value.get<std::string>() : "");
        bool isLive = change(key, value);
        if (key.rfind("save_backup", 0) == 0)
            session.ApplySaveBackupSettings();
        if (key == "sram_dir" && !oldFolder.empty() && SaveSettings::Read(*host.Settings).Folder.Path != oldFolder)
            ui.Toast("Games with a save in the old folder keep using it there");
        // a running game keeps its save and its states' folders
        return isLive && key != "use_rom_dir" && key != "sram_dir" && key != "save_state_location";
    };
}

void ShowRefusedStart(Ui::App& ui, GameSession& session, const std::string& path, std::function<void()> startAgain)
{
    if (session.BootError.empty())
    {
        ui.Toast("Couldn't open " + PathToUtf8(PathFromUtf8(path).filename()));
        return;
    }
    Ui::QuestionSpec question;
    question.Id = "start-refused";
    question.Title = session.CanBootWithNewSave ? "Start with a new save?" : "The game can't start";
    question.Body = session.BootError;
    question.No = "Close";
    if (session.CanBootWithNewSave)
    {
        question.Yes = "Start new";
        question.No = "Don't start";
        question.Accept = [&session, path, startAgain = std::move(startAgain)](Ui::App&)
        {
            session.AllowNewSave(path);
            startAgain();
        };
    }
    ui.Push(Ui::MakeQuestionScreen(std::move(question)));
}

}
