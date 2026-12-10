// Controls for a Lua script's options (switch, slider, choice, layout), shared by settings and pause menu.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "lua/LuaScriptOption.h"

namespace Ui
{

class App;
struct Host;

// Reports [key]'s new canonical value from the row or from the list it opened.
using LuaOptionChanged = std::function<void(App& app, const std::string& key, const std::string& value)>;

// The layouts a layout option offers after "Don't change", and their display names.
std::vector<Frontend::LuaLayoutChoice> LuaLayoutChoices(Host& host);
std::string LuaLayoutName(const Frontend::LuaLayoutChoice& choice);

// Draws [options] as rows; true when focus is on a slider or choice (for footer hints).
bool LuaOptionRows(App& app, const std::vector<Frontend::LuaScriptOption>& options, const std::map<std::string, std::string>& values,
    const LuaOptionChanged& changed);

}
