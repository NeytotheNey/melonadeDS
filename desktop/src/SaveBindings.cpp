#include "SaveBindings.h"

#include <filesystem>
#include <string>
#include <utility>

#include "DesktopEventMessenger.h"
#include "GameSession.h"
#include "Settings.h"
#include "ui/Host.h"
#include "ui/Screens.h"
#include "ui/Ui.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

void WriteAndLeave(Ui::App& ui, GameSession& session, std::function<void()> leave)
{
    // (empty when the save's writer succeeded in this moment)
    std::string file = session.WriteSaves() ? "" : session.FailedSavePath();
    if (file.empty())
    {
        leave();
        return;
    }
    // (a minimized window draws nothing, so the question couldn't be seen)
    ui.ShowWindow();
    if (ui.HasScreen(Ui::SAVE_FAILED_ID))
        return;
    auto tryAgain = [&, leave]
    {
        WriteAndLeave(ui, session, leave);
        if (ui.HasScreen(Ui::SAVE_FAILED_ID))
            ui.Toast("The save still can't be written");
    };
    ui.Push(Ui::MakeSaveFailedScreen(file, std::move(tryAgain), std::move(leave)));
}

}

void LeaveGame(Ui::App& ui, GameSession& session, std::function<void()> leave)
{
    if (!session.Emu)
    {
        leave();
        return;
    }
    session.LeaveMultiplayer();
    session.AfterSave([&, leave = std::move(leave)] { WriteAndLeave(ui, session, leave); });
}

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
