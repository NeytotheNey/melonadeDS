#include "SystemBindings.h"

#include <string>
#include <utility>

#include "CommandLine.h"
#include "EmulatorThread.h"
#include "GameSession.h"
#include "Settings.h"
#include "ui/Host.h"

namespace Frontend
{

void BindSystem(Ui::Host& host, GameSession& session, EmulatorThread& emuThread, Options& opts, Settings& settings)
{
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
