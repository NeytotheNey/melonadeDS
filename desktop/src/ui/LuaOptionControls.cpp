#include "LuaOptionControls.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <utility>

#include "Host.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "layout/Layouts.h"
#include "lua/LuaText.h"

namespace Ui
{

namespace
{

using Frontend::LuaLayoutChoice;
using Frontend::LuaScriptOption;

// the app's lua_script_option_layout_dont_change and lua_script_option_layout_missing
constexpr const char* kDontChange = "Don't change";
constexpr const char* kLayoutMissing = "Layout not found";

std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return text;
}

void ToggleControl(App& app, const LuaScriptOption& option, const std::string& value, const LuaOptionChanged& changed)
{
    bool on = value == "true";
    if (ToggleRow(app, "##toggle", 0, option.Label.c_str(), nullptr, on))
        changed(app, option.Key, on ? "false" : "true");
}

// a slider over the option's steps, its value shown as the header's decimals give it
bool NumberControl(App& app, const LuaScriptOption& option, const std::string& value, const LuaOptionChanged& changed)
{
    int step = option.StepOf(Frontend::LuaText::ParseDouble(value).value_or(option.NumberDefault)).value_or(0);
    int to = SliderRow(app, "##number", 0, option.Label.c_str(), [&option](int s) { return option.Format(option.ValueAt(s)); }, step,
        option.StepCount);
    bool focused = ImGui::IsItemFocused();
    if (to >= 0 && to != step)
        changed(app, option.Key, option.Format(option.ValueAt(to)));
    return focused;
}

// Left / Right go through the values, confirm opens the list of them
bool ChoiceControl(App& app, const LuaScriptOption& option, const std::string& value, const LuaOptionChanged& changed)
{
    int index = (int)(std::find(option.Values.begin(), option.Values.end(), value) - option.Values.begin());
    int picked = SelectorRow(app, "##choice", option.Label.c_str(), nullptr, option.Values, index);
    bool focused = ImGui::IsItemFocused();
    if (picked >= 0)
        changed(app, option.Key, option.Values[picked]);
    return focused;
}

// "Don't change" and the player's layouts, a deleted one shown as not found
bool LayoutControl(App& app, const LuaScriptOption& option, const std::string& value, const LuaOptionChanged& changed)
{
    std::optional<std::string> layoutId = LuaScriptOption::GetLayoutId(value);
    std::vector<std::string> names {kDontChange};
    std::vector<std::string> ids {LuaScriptOption::DONT_CHANGE};
    int current = layoutId ? -1 : 0;
    for (const LuaLayoutChoice& layout : LuaLayoutChoices(app.GetHost()))
    {
        if (layoutId && Lower(layout.Id) == *layoutId)
            current = (int)names.size();
        names.push_back(LuaLayoutName(layout));
        ids.push_back(LuaScriptOption::GetLayoutId(layout.Id).value_or(layout.Id));
    }
    if (current < 0)
    {
        current = (int)names.size();
        names.push_back(kLayoutMissing);
        ids.push_back(value);
    }
    int picked = SelectorRow(app, "##layout", option.Label.c_str(), nullptr, names, current);
    bool focused = ImGui::IsItemFocused();
    if (picked >= 0)
        changed(app, option.Key, ids[picked]);
    return focused;
}

}

std::vector<LuaLayoutChoice> LuaLayoutChoices(Host& host)
{
    if (!host.Layouts)
        return {};
    std::vector<Frontend::LayoutConfiguration> configs;
    for (const Frontend::LayoutChoice& choice : host.Layouts->All())
        configs.push_back(choice.Config);
    return Frontend::ToLuaLayoutChoices(configs);
}

std::string LuaLayoutName(const LuaLayoutChoice& choice)
{
    if (choice.Name)
        return *choice.Name;
    return choice.UnnamedNumber > 0 ? "Unnamed layout " + std::to_string(choice.UnnamedNumber) : "Unnamed layout";
}

bool LuaOptionRows(App& app, const std::vector<LuaScriptOption>& options, const std::map<std::string, std::string>& values,
    const LuaOptionChanged& changed)
{
    bool changeFocused = false;
    for (int i = 0; i < (int)options.size(); i++)
    {
        const LuaScriptOption& option = options[i];
        if (std::optional<std::string> heading = Frontend::SectionHeadingBefore(options, i))
            SectionLabel(app, heading->c_str());
        auto stored = values.find(option.Key);
        std::string value = stored != values.end() ? stored->second : option.Resolve(std::nullopt);
        ImGui::PushID(option.Key.c_str());
        switch (option.OptionKind)
        {
        case LuaScriptOption::Kind::Toggle:
            ToggleControl(app, option, value, changed);
            break;
        case LuaScriptOption::Kind::Number:
            changeFocused |= NumberControl(app, option, value, changed);
            break;
        case LuaScriptOption::Kind::Choice:
            changeFocused |= ChoiceControl(app, option, value, changed);
            break;
        case LuaScriptOption::Kind::Layout:
            changeFocused |= LayoutControl(app, option, value, changed);
            break;
        }
        ImGui::PopID();
    }
    return changeFocused;
}

}
