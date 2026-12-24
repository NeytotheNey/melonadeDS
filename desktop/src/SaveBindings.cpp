#include "SaveBindings.h"

#include <filesystem>
#include <string>
#include <utility>

#include "DesktopEventMessenger.h"
#include "GameSession.h"
#include "Settings.h"
#include "ui/Host.h"

namespace fs = std::filesystem;

namespace Frontend
{

void BindSaves(Ui::Host& host, GameSession& session, DesktopEventMessenger& messenger)
{
    host.ListSaveBackups = [&](const std::string& romPath, auto done)
    {
        fs::path save = PathFromUtf8(session.SavePathOf(romPath));
        session.Backups.Run([&, save, done]
        {
            messenger.Post([done, backups = session.Backups.List(save)] { done(backups); });
        });
    };
    host.RestoreSaveBackup = [&](const std::string& romPath, const std::string& name, auto done)
    {
        fs::path save = PathFromUtf8(session.SavePathOf(romPath));
        session.Backups.Run([&, save, name, keep = session.SaveBackupsToKeep(), done]
        {
            messenger.Post([done, result = session.Backups.Restore(save, name, keep)] { done(result); });
        });
    };
    host.ChangeSetting = [&, change = std::move(host.ChangeSetting)](const std::string& key, const picojson::value& value)
    {
        bool isLive = change(key, value);
        if (key.rfind("save_backup", 0) == 0)
            session.ApplySaveBackupSettings();
        return isLive;
    };
}

}
