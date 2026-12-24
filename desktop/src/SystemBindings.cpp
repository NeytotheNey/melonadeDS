#include "SystemBindings.h"

#include <string>
#include <utility>

#include "ui/Host.h"

namespace Frontend
{

void BindSystem(Ui::Host& host)
{
    host.ChangeSetting = [change = std::move(host.ChangeSetting)](const std::string& key, const picojson::value& value)
    {
        bool isLive = change(key, value);
        // the console, the BIOS and the JIT are set up as a game boots
        if (key == "enable_jit" || key == "console_type" || key == "use_custom_bios" || key == "bios_dir" || key == "dsi_bios_dir"
            || key == "show_bios")
            return false;
        return isLive;
    };
}

}
