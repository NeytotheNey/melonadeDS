#include "InputBindings.h"

#include <string>
#include <utility>

#include "CoreSettings.h"
#include "Input.h"
#include "MicInput.h"
#include "RomConfig.h"
#include "Settings.h"
#include "ui/Host.h"

namespace Frontend
{

void BindInput(Ui::Host& host, Input& input, MicInput& mic, Settings& settings)
{
    host.Input = &input;
    mic.SetSource(ReadCoreSettings(settings).MicSource);
    host.GameMicSource = [&mic]() -> std::string
    {
        // MicInput's sources are RomConfig's after its Default
        int source = mic.GetGameSource();
        return source >= 0 ? RomConfig::MicSourceName((RomConfig::MicSource)(source + (int)RomConfig::MicSource::None)) : "";
    };
    host.ChangeSetting = [&, change = std::move(host.ChangeSetting)](const std::string& key, const picojson::value& value)
    {
        bool isLive = change(key, value);
        if (key == "desktop_rumble")
        {
            input.RumbleEnabled = settings.GetBool("desktop_rumble", true);
            if (!input.RumbleEnabled)
                input.StopRumble();
        }
        if (key == "mic_source")
        {
            mic.SetSource(ReadCoreSettings(settings).MicSource);
            return true;
        }
        // a game's width is set as it boots
        if (key == "widescreen_default")
            return false;
        return isLive;
    };
}

}
