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

// the picked folder with its place on its drive, so a drive that's gone is told from an empty folder
void StoreFolderPlace(Settings& settings)
{
    std::string folder = settings.GetString("sram_dir", "");
    std::string place = folder.empty() ? "" : PlaceInFileSystem(PathFromUtf8(folder));
    picojson::array list;
    if (!place.empty())
        list = {picojson::value(folder), picojson::value(place)};
    if (settings.IsOverridden("sram_dir"))
        settings.Override(SAVE_FOLDER_PLACE_KEY, picojson::value(list));
    else if (!list.empty() || settings.Find(SAVE_FOLDER_PLACE_KEY))
        settings.Set(SAVE_FOLDER_PLACE_KEY, picojson::value(list));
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
        fs::path oldFolder = SaveSettings::Read(*host.Settings).Folder;
        bool isLive = change(key, value);
        if (key.rfind("save_backup", 0) == 0)
            session.ApplySaveBackupSettings();
        if (key == "sram_dir")
        {
            StoreFolderPlace(*host.Settings);
            if (!oldFolder.empty() && oldFolder != SaveSettings::Read(*host.Settings).Folder)
                ui.Toast("The saves in the old folder stay there. Games don't look for them there anymore");
        }
        // a running game keeps its save and its states' folders
        return isLive && key != "use_rom_dir" && key != "sram_dir" && key != "save_state_location";
    };
}

}
