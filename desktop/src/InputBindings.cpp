#include "InputBindings.h"

#include <string>
#include <utility>

#include "Input.h"
#include "Settings.h"
#include "ui/Host.h"

namespace Frontend
{

void BindInput(Ui::Host& host, Input& input, Settings& settings)
{
    host.Input = &input;
    host.ChangeSetting = [&, change = std::move(host.ChangeSetting)](const std::string& key, const picojson::value& value)
    {
        bool isLive = change(key, value);
        if (key == "desktop_rumble")
        {
            input.RumbleEnabled = settings.GetBool("desktop_rumble", true);
            if (!input.RumbleEnabled)
                input.StopRumble();
        }
        // a game's width is set as it boots
        if (key == "widescreen_default")
            return false;
        return isLive;
    };
}

}
