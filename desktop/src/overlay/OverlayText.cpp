#include "OverlayText.h"

#include <algorithm>
#include <cmath>

namespace Frontend
{

namespace
{

constexpr int64_t MEGABYTES_SHOWN_IN_GIGABYTES = 1000;
// the longest label, VRAM or TEMP
constexpr size_t STACKED_LABEL_WIDTH = 4;

std::string Tenths(int64_t tenths, const char* unit)
{
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + unit;
}

class ItemList
{
public:
    explicit ItemList(bool isStacked) : IsStacked(isStacked) {}

    // [label] and the values that are there, or nothing without any
    void Add(const std::string& label, const std::vector<std::string>& values)
    {
        std::string text;
        for (const std::string& value : values)
        {
            if (!value.empty())
                text += (text.empty() ? "" : " ") + value;
        }
        if (!text.empty())
            Items.push_back({{Label(label), OverlayInk::Label}, {text, OverlayInk::Value}});
    }
    void AddFps(int fps)
    {
        std::string number = std::to_string(fps);
        if (IsStacked)
            Items.push_back({{Label("FPS"), OverlayInk::Label}, {number, OverlayInk::Fps}});
        else
            Items.push_back({{number, OverlayInk::Fps}, {" FPS", OverlayInk::Label}});
    }
    // a value that explains itself on a single line
    void AddUnlabeled(const std::string& stackedLabel, const std::string& value)
    {
        if (IsStacked)
            Add(stackedLabel, {value});
        else
            Items.push_back({{value, OverlayInk::Value}});
    }

    std::vector<OverlayItem> Items;

private:
    // stacked, with the spaces that put the values in one column
    std::string Label(std::string label) const
    {
        label.resize(IsStacked ? std::max(label.size(), STACKED_LABEL_WIDTH) + 1 : label.size() + 1, ' ');
        return label;
    }

    bool IsStacked;
};

std::string Percent(const std::optional<int>& value) { return value ? std::to_string(*value) + "%" : ""; }
std::string Degrees(const std::optional<int>& value) { return value ? std::to_string(*value) + "\xc2\xb0""C" : ""; }
std::string Clock(const std::optional<int>& value) { return value ? OverlayClock(*value) : ""; }
std::string Memory(const std::optional<int64_t>& value) { return value ? OverlayMemory(*value) : ""; }

}

const OverlaySetting OVERLAY_MONITORS[(int)PerformanceMonitor::Count] = {
    {PerformanceMonitor::Fps, "perf_overlay_fps", true},
    {PerformanceMonitor::OnePercentLow, "perf_overlay_one_percent_low", true},
    {PerformanceMonitor::Cpu, "perf_overlay_cpu", true},
    {PerformanceMonitor::Gpu, "perf_overlay_gpu", true},
    {PerformanceMonitor::Ram, "perf_overlay_ram", true},
    {PerformanceMonitor::GpuMemory, "perf_overlay_gpu_memory", false},
    {PerformanceMonitor::Temperature, "perf_overlay_temperature", true},
    {PerformanceMonitor::FrameTimeGraph, "perf_overlay_frame_time_graph", true},
};

OverlaySettings ReadOverlaySettings(const std::function<std::string(const char* key)>& text, const std::function<bool(const char* key, bool fallback)>& flag,
    int opacityPercent)
{
    OverlaySettings settings;
    settings.IsEnabled = flag("perf_overlay_enabled", false);
    settings.IsOnTopScreen = text("perf_overlay_screen") != "bottom";
    std::string corner = text("perf_overlay_position"), size = text("perf_overlay_text_size");
    settings.IsLeft = corner != "top_right" && corner != "bottom_right";
    settings.IsTop = corner != "bottom_left" && corner != "bottom_right";
    settings.TextSize = size == "small" ? 11.f : size == "large" ? 16.f : 13.f;
    settings.OpacityPercent = std::clamp(opacityPercent, 0, 100);
    settings.Config.IsFull = text("perf_overlay_look") == "full";
    settings.Config.IsStacked = text("perf_overlay_layout") == "stacked";
    for (const OverlaySetting& monitor : OVERLAY_MONITORS)
        settings.Config.Monitors.Set(monitor.Monitor, flag(monitor.Key, monitor.IsOnByDefault));
    return settings;
}

std::vector<OverlayItem> MakeOverlayItems(const OverlayValues& values, bool isFull, bool isStacked)
{
    ItemList list(isStacked);
    if (values.Fps)
        list.AddFps(*values.Fps);
    list.Add("1%", {values.OnePercentLowFps ? std::to_string(*values.OnePercentLowFps) : ""});
    if (isFull)
    {
        list.Add("CPU", {Percent(values.CpuPercent), Clock(values.CpuClockMhz), Degrees(values.CpuTemperatureC)});
        list.Add("GPU", {Percent(values.GpuPercent), Clock(values.GpuClockMhz), Degrees(values.GpuTemperatureC)});
    }
    else
    {
        list.Add("CPU", {Percent(values.CpuPercent)});
        list.Add("GPU", {Percent(values.GpuPercent)});
    }
    list.Add("RAM", {Memory(values.RamKb)});
    if (isFull && values.SystemUsedKb && values.SystemTotalKb)
        list.Add("SYS", {OverlayMemory(*values.SystemUsedKb) + "/" + OverlayMemory(*values.SystemTotalKb)});
    list.Add("VRAM", {Memory(values.GpuMemoryKb)});
    if (isFull)
        list.Add("BAT", {Degrees(values.BatteryTemperatureC)});
    else if (values.TemperatureC)
        list.AddUnlabeled("TEMP", Degrees(values.TemperatureC));
    return std::move(list.Items);
}

std::string OverlayMemory(int64_t kb)
{
    int64_t mb = kb / 1024;
    return mb < MEGABYTES_SHOWN_IN_GIGABYTES ? std::to_string(mb) + "M" : Tenths(std::llround(kb * 10. / (1024 * 1024)), "G");
}

std::string OverlayClock(int mhz)
{
    return mhz < 1000 ? std::to_string(mhz) + "MHz" : Tenths(std::llround(mhz / 100.), "GHz");
}

OverlayLines BreakOverlayLines(const std::vector<float>& widths, float gap, float most, bool isStacked)
{
    OverlayLines lines;
    float end = 0;
    for (size_t i = 0; i < widths.size(); i++)
    {
        bool isNewLine = i == 0 || isStacked || end + gap + widths[i] > most;
        lines.Count += isNewLine;
        float x = isNewLine ? 0 : end + gap;
        lines.Places.push_back({lines.Count - 1, x});
        end = x + widths[i];
        lines.Width = std::max(lines.Width, end);
    }
    return lines;
}

OverlayBox PlaceOverlay(const OverlayBox& screen, const OverlayBox& bounds, bool isLeft, bool isTop, float width, float height, float margin)
{
    // moved inside [least, least + room), or to its start when it's too big
    auto keepInside = [](float start, float size, float least, float room) { return std::max(least, std::min(start, least + room - size)); };
    float x = isLeft ? screen.X + margin : screen.X + screen.W - margin - width;
    float y = isTop ? screen.Y + margin : screen.Y + screen.H - margin - height;
    return {keepInside(x, width, bounds.X, bounds.W), keepInside(y, height, bounds.Y, bounds.H), width, height};
}

float OverlayGraphHeight(float frameMs)
{
    return std::clamp(frameMs / (2 * DS_FRAME_MS), 0.f, 1.f);
}

OverlayValues ExampleOverlayValues(const MonitorSet& checked, const MonitorSet& unavailable)
{
    using M = PerformanceMonitor;
    auto isRead = [&](M monitor) { return checked.Has(monitor) && !unavailable.Has(monitor); };
    OverlayValues values;
    if (isRead(M::Fps))
        values.Fps = 60;
    if (isRead(M::OnePercentLow))
        values.OnePercentLowFps = 54;
    if (isRead(M::Cpu))
    {
        values.CpuPercent = 34;
        values.CpuClockMhz = 3200;
    }
    if (isRead(M::Gpu))
    {
        values.GpuPercent = 61;
        values.GpuClockMhz = 680;
    }
    if (isRead(M::Ram))
    {
        values.RamKb = 412 * 1024;
        values.SystemUsedKb = 7372 * 1024;
        values.SystemTotalKb = 11366 * 1024;
    }
    if (isRead(M::GpuMemory))
        values.GpuMemoryKb = 96 * 1024;
    if (isRead(M::Temperature))
    {
        values.CpuTemperatureC = values.TemperatureC = 61;
        values.GpuTemperatureC = 58;
    }
    return values;
}

}
