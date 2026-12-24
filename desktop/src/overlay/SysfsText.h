// Reads the texts of /proc and /sys for the performance overlay; plain logic, tested alone.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Frontend
{

// the number [text] starts with, after blanks; none when it doesn't start with one
std::optional<int64_t> LeadingNumber(std::string_view text);
// the number after [label] at a line's start ("MemAvailable:", "drm-pdev:"), none without the line
std::optional<int64_t> LabeledNumber(std::string_view text, std::string_view label);
// the rest of that line without blanks around it, "" without the line
std::string LabeledText(std::string_view text, std::string_view label);
// the pages in memory in /proc/self/statm
std::optional<int64_t> ResidentPages(std::string_view statm);
// an fdinfo's GPU time: the sum of its drm-engine- lines
int64_t DrmEngineNs(std::string_view fdinfo);

// a hwmon chip, or a thermal zone's type, that measures the CPU
bool IsCpuChip(std::string_view name);
bool IsCpuZone(std::string_view type);
// Degrees Celsius of a sensor in thousandths, tenths or whole degrees; none when that's no temperature of a computer.
std::optional<double> SensorCelsius(int64_t value);
// the same of a power supply's sensor, or a graphics card's on Windows, which is always in tenths
std::optional<double> BatteryCelsius(int64_t tenths);

}
