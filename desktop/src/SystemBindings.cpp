#include "SystemBindings.h"

#include <string>
#include <utility>

#include "CommandLine.h"
#include "DesktopEventMessenger.h"
#include "EmulatorThread.h"
#include "GameSession.h"
#include "Settings.h"
#include "ui/Host.h"
#include "ui/Ui.h"

namespace Frontend
{

namespace
{

void BindFirmware(Ui::Host& host, Ui::App& ui, GameSession& session, DesktopEventMessenger& messenger)
{
    host.IsFirmware = [&] { return session.IsFirmware; };
    host.GameTitle = [&, title = std::move(host.GameTitle)] { return session.IsFirmware ? "Firmware" : title(); };
    host.BootFirmware = [&](bool isDsi)
    {
        if (host.IsBooting())
        {
            ui.Toast("Another game is starting");
            return;
        }
        // after this pass, as the menus that asked are still drawing
        messenger.Post([&, isDsi]
        {
            if (session.BootFirmware(isDsi))
            {
                ui.CloseAll();
                return;
            }
            // a game that ran before is stopped
            if (!session.Emu && ui.TopId() != "library")
                ui.ShowStart();
            ui.Toast(session.BootError);
        });
    };
    // the menus and the hotkeys don't offer these; without a game there's no name for their files
    host.SaveSlot = [&, save = std::move(host.SaveSlot)](int slot, std::function<void(bool)> done)
    {
        session.IsFirmware ? done(false) : save(slot, std::move(done));
    };
    host.LoadSlot = [&, load = std::move(host.LoadSlot)](int slot, std::function<void(bool)> done)
    {
        session.IsFirmware ? done(false) : load(slot, std::move(done));
    };
    host.LoadRewind = [&, load = std::move(host.LoadRewind)](int frame, std::function<void(bool)> done)
    {
        session.IsFirmware ? done(false) : load(frame, std::move(done));
    };
}

}

void BindSystem(Ui::Host& host, Ui::App& ui, GameSession& session, EmulatorThread& emuThread, DesktopEventMessenger& messenger, Options& opts,
    Settings& settings)
{
    BindFirmware(host, ui, session, messenger);
    host.ChangeSetting = [&, change = std::move(host.ChangeSetting)](const std::string& key, const picojson::value& value)
    {
        bool isLive = change(key, value);
        // the console, the BIOS, the firmware and the JIT are set up as a game boots
        if (key == "enable_jit" || key == "console_type" || key == "use_custom_bios" || key == "bios_dir" || key == "dsi_bios_dir"
            || key == "show_bios" || key.starts_with("firmware_settings_") || key == "internal_mac_address" || key == "internal_randomize_mac_address"
            || key == "custom_randomize_mac_address")
            return false;
        if (key == "audio_interpolation" || key == "audio_bitrate" || key == "adaptive_3d" || key == "sync_rtc_to_device")
        {
            // the emulator thread reads them while a game runs
            CoreSettings core = ReadCoreSettings(settings);
            if (session.Emu)
                emuThread.Post([&, core](MelonDSAndroid::MelonInstance& instance) { opts.Core = core; session.UpdateConfiguration(instance); });
            else
                opts.Core = core;
        }
        return isLive;
    };
}

}
