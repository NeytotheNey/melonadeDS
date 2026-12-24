#include "SysfsText.h"

#include <algorithm>
#include <array>
#include <charconv>

namespace Frontend
{

namespace
{

constexpr double MAX_PLAUSIBLE_CELSIUS = 150;
constexpr std::string_view BLANKS = " \t\r\n";

std::string_view Trimmed(std::string_view text)
{
    size_t first = text.find_first_not_of(BLANKS);
    return first == std::string_view::npos ? std::string_view() : text.substr(first, text.find_last_not_of(BLANKS) - first + 1);
}

// the next line of [text], which is taken off it
std::string_view TakeLine(std::string_view& text)
{
    size_t end = std::min(text.find('\n'), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    return line;
}

std::optional<double> Plausible(double celsius)
{
    return celsius > 0 && celsius < MAX_PLAUSIBLE_CELSIUS ? std::optional(celsius) : std::nullopt;
}

bool Contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

}

std::optional<int64_t> LeadingNumber(std::string_view text)
{
    text = Trimmed(text);
    int64_t number = 0;
    if (std::from_chars(text.data(), text.data() + text.size(), number).ec != std::errc())
        return std::nullopt;
    return number;
}

std::string LabeledText(std::string_view text, std::string_view label)
{
    while (!text.empty())
    {
        std::string_view line = TakeLine(text);
        if (line.starts_with(label))
            return std::string(Trimmed(line.substr(label.size())));
    }
    return "";
}

std::optional<int64_t> LabeledNumber(std::string_view text, std::string_view label)
{
    return LeadingNumber(LabeledText(text, label));
}

std::optional<int64_t> ResidentPages(std::string_view statm)
{
    size_t second = statm.find(' ');
    return second == std::string_view::npos ? std::nullopt : LeadingNumber(statm.substr(second));
}

int64_t DrmEngineNs(std::string_view fdinfo)
{
    int64_t sum = 0;
    while (!fdinfo.empty())
    {
        std::string_view line = TakeLine(fdinfo);
        size_t colon = line.find(':');
        // (drm-engine-capacity- lines count engines)
        if (line.starts_with("drm-engine-") && !line.starts_with("drm-engine-capacity-") && colon != std::string_view::npos)
            sum += LeadingNumber(line.substr(colon + 1)).value_or(0);
    }
    return sum;
}

bool IsCpuChip(std::string_view name)
{
    constexpr std::array<std::string_view, 5> CHIPS = {"k10temp", "zenpower", "coretemp", "cpu_thermal", "cpu"};
    return std::find(CHIPS.begin(), CHIPS.end(), Trimmed(name)) != CHIPS.end();
}

bool IsCpuZone(std::string_view type)
{
    // a "trip" zone reads a fixed threshold, not a temperature
    return (Contains(type, "cpu") || Contains(type, "x86_pkg_temp")) && !Contains(type, "trip");
}

std::optional<double> SensorCelsius(int64_t value)
{
    return Plausible(value >= 1000 ? value / 1000. : value > MAX_PLAUSIBLE_CELSIUS ? value / 10. : (double)value);
}

std::optional<double> BatteryCelsius(int64_t tenths)
{
    return Plausible(tenths / 10.);
}

}
