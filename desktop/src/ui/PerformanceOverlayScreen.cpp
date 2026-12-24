// Settings > Performance > Performance overlay: how it looks and what it shows, under an example of it.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "PerformanceOverlay.h"
#include "Screens.h"
#include "Settings.h"
#include "SettingsRows.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"
#include "overlay/SystemSources.h"

namespace Ui
{

namespace
{

using Frontend::PerformanceMonitor;
using Frontend::SystemSources;

constexpr float PAGE_WIDTH = 860;
constexpr float PREVIEW_PADDING = 6, PREVIEW_MIN_HEIGHT = 120;
// stands in for a game picture
constexpr ImU32 PREVIEW_START = IM_COL32(0x3B, 0x6E, 0xA8, 0xFF), PREVIEW_MIDDLE = IM_COL32(0x5D, 0x92, 0x8A, 0xFF), PREVIEW_END = IM_COL32(0x7F, 0xB5, 0x6B, 0xFF);
constexpr int OPACITY_STEP = 5;
const char* const NOT_AVAILABLE = "Not available on this device";

struct Option { const char* Value; const char* Name; };

// steady frames with a few slow ones, so the graph has something to show
std::vector<float> ExampleFrameTimes()
{
    std::vector<float> times((size_t)Frontend::OVERLAY_GRAPH_FRAMES, 16.7f);
    for (size_t i = 52; i < times.size(); i += 53)
        times[i] = 22;
    times[150] = 33;
    return times;
}

class PerformanceOverlayScreen : public Screen
{
public:
    const char* Id() const override { return "settings/performance/overlay"; }
    bool ShowsCovered() const override { return true; }
    bool IsWaiting() const override { return !Probe || !Probe->IsDone; }

    void Draw(App& app) override
    {
        if (!Probe)
            StartProbe();
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        if (ScreenHeader(app, "Performance overlay", true))
            app.Pop();
        // opened or back on top: the focus is about to move
        if (WantFocus)
            IgnoreHeldSideways();
        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(PAGE_WIDTH)), x = Snap(app, win.x + (size.x - width) / 2);
        float y = win.y + app.Px(HEADER_HEIGHT);
        Frontend::OverlaySettings overlay = ReadOverlay(*app.GetHost().Settings);
        float preview = DrawPreview(app, overlay, ImVec2(x, y), width);
        // it grew or shrank: the row in focus comes back into sight
        if (preview != PreviewHeight)
            WantFocus = true;
        PreviewHeight = preview;
        y += preview + app.Px(12);

        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##rows", ImVec2(width, std::max(win.y + size.y - FooterHeight(app) - app.Px(10) - y, 1.f)), ImGuiChildFlags_NavFlattened);
        IsAdjustFocused = false;
        DrawRows(app, overlay);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        FooterHints(app, {{"\xe2\x80\xb9 \xe2\x80\xba", "Adjust", IsAdjustFocused}, {"A|Enter", "Select"}, {"B|Esc", "Back"}}, app.Terminal().Ground);
    }

private:
    // what this computer gives, looked up by a thread that nothing waits for
    struct Availability
    {
        std::atomic_bool IsDone = false;
        Frontend::MonitorSet Missing;
        SystemSources::TemperatureFrom Temperature = SystemSources::TemperatureFrom::None;
    };

    void StartProbe()
    {
        Probe = std::make_shared<Availability>();
        std::thread([probe = Probe]
        {
            SystemSources sources;
            sources.Probe();
            probe->Temperature = sources.TemperatureSource();
            probe->Missing.Set(PerformanceMonitor::Cpu, !SystemSources::CpuSeconds());
            probe->Missing.Set(PerformanceMonitor::Ram, !sources.ResidentKb());
            probe->Missing.Set(PerformanceMonitor::Gpu, !sources.HasGpuLoad());
            probe->Missing.Set(PerformanceMonitor::GpuMemory, !sources.HasGpuMemory());
            probe->Missing.Set(PerformanceMonitor::Temperature, probe->Temperature == SystemSources::TemperatureFrom::None);
            probe->IsDone = true;
        }).detach();
    }

    Frontend::MonitorSet Missing() const { return Probe->IsDone ? Probe->Missing : Frontend::MonitorSet(); }

    // the overlay with example values in its corner of a picture; returns its height
    float DrawPreview(App& app, const Frontend::OverlaySettings& overlay, ImVec2 pos, float width)
    {
        const Frontend::OverlayConfig& config = overlay.Config;
        Frontend::PerformanceSampler::Sample sample;
        sample.Items = Frontend::MakeOverlayItems(Frontend::ExampleOverlayValues(config.Monitors, Missing()), config.IsFull, config.IsStacked);
        if (config.IsGraphShown())
            sample.FrameTimesMs = ExampleFrameTimes();
        float padding = app.Px(PREVIEW_PADDING);
        OverlayPanel panel(app, overlay, sample, width - 2 * padding);
        bool isShown = overlay.IsEnabled && !sample.IsEmpty();
        float height = Snap(app, std::max(app.Px(PREVIEW_MIN_HEIGHT), isShown ? panel.Size().y + 2 * padding : 0));
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilledMultiColor(pos, ImVec2(pos.x + width, pos.y + height), PREVIEW_START, PREVIEW_MIDDLE, PREVIEW_END, PREVIEW_MIDDLE);
        if (isShown)
        {
            Frontend::OverlayBox picture {pos.x, pos.y, width, height};
            Frontend::OverlayBox place = Frontend::PlaceOverlay(picture, picture, overlay.IsLeft, overlay.IsTop, panel.Size().x, panel.Size().y, padding);
            panel.Draw(app, draw, Snap(app, ImVec2(place.X, place.Y)));
        }
        return height;
    }

    static void Change(App& app, const char* key, const picojson::value& value)
    {
        app.GetHost().ChangeSetting(key, value);
    }

    void Toggle(App& app, const char* key, const char* title, const char* summary, bool isOn, bool isDefault, bool enabled)
    {
        if (ToggleRow(app, key, 0, title, summary, isOn, isDefault, enabled))
            Change(app, key, picojson::value(!isOn));
    }

    // a list whose first option is the default
    void Selector(App& app, const char* key, const char* title, const std::vector<Option>& options, bool enabled, const char* summary = nullptr)
    {
        std::string value = app.GetHost().Settings->GetString(key, "");
        std::vector<std::string> names;
        int index = 0;
        for (size_t i = 0; i < options.size(); i++)
        {
            names.push_back(options[i].Name);
            if (value == options[i].Value)
                index = (int)i;
        }
        int picked = SelectorRow(app, key, title, summary, names, index, false, false, enabled);
        IsAdjustFocused |= ImGui::IsItemFocused();
        if (picked >= 0)
            Change(app, key, picojson::value(std::string(options[picked].Value)));
    }

    void DrawRows(App& app, const Frontend::OverlaySettings& overlay)
    {
        bool isOn = overlay.IsEnabled;
        SectionLabel(app, "Performance overlay");
        Toggle(app, "perf_overlay_enabled", "Show overlay", "", isOn, true, true);
        Selector(app, "perf_overlay_screen", "Screen", {{"top", "Top screen"}, {"bottom", "Bottom screen"}}, isOn,
            "When a layout shows only one screen, the overlay follows the one you can see");
        Selector(app, "perf_overlay_position", "Position",
            {{"top_left", "Top left"}, {"top_right", "Top right"}, {"bottom_left", "Bottom left"}, {"bottom_right", "Bottom right"}}, isOn);
        Selector(app, "perf_overlay_look", "Look", {{"minimal", "Minimal"}, {"full", "Full"}}, isOn,
            overlay.Config.IsFull ? "Adds the clocks, a temperature for each, and the system's memory in use" : "One value for each monitor");
        Selector(app, "perf_overlay_layout", "Layout", {{"single_line", "Single line"}, {"stacked", "Stacked"}}, isOn);
        Selector(app, "perf_overlay_text_size", "Text size", {{"medium", "Medium"}, {"small", "Small"}, {"large", "Large"}}, isOn);
        int step = (overlay.OpacityPercent + OPACITY_STEP / 2) / OPACITY_STEP;
        int picked = SliderRow(app, "perf_overlay_opacity", 0, "Background opacity", [](int shown) { return std::to_string(shown * OPACITY_STEP) + "%"; },
            step, 100 / OPACITY_STEP, false, isOn);
        IsAdjustFocused |= ImGui::IsItemFocused();
        if (picked >= 0 && picked != step)
            Change(app, "perf_overlay_opacity", picojson::value((double)(picked * OPACITY_STEP)));

        SectionLabel(app, "Monitors");
        for (const Frontend::OverlaySetting& monitor : Frontend::OVERLAY_MONITORS)
        {
            bool isMissing = Missing().Has(monitor.Monitor);
            Toggle(app, monitor.Key, TitleOf(monitor.Monitor), isMissing ? NOT_AVAILABLE : SummaryOf(monitor.Monitor),
                overlay.Config.Monitors.Has(monitor.Monitor), false, isOn && !isMissing);
        }
    }

    static const char* TitleOf(PerformanceMonitor monitor)
    {
        switch (monitor)
        {
        case PerformanceMonitor::Fps: return "FPS";
        case PerformanceMonitor::OnePercentLow: return "1% low";
        case PerformanceMonitor::Cpu: return "CPU";
        case PerformanceMonitor::Gpu: return "GPU";
        case PerformanceMonitor::Ram: return "RAM";
        case PerformanceMonitor::GpuMemory: return "GPU memory";
        case PerformanceMonitor::Temperature: return "Temperature";
        default: return "Frame time graph";
        }
    }

    const char* SummaryOf(PerformanceMonitor monitor) const
    {
        switch (monitor)
        {
        case PerformanceMonitor::OnePercentLow: return "Average of the slowest 1% of frames over the last 10 seconds";
        case PerformanceMonitor::Cpu: return "melonadeDS's CPU use";
        case PerformanceMonitor::Gpu: return "The graphics card's load, from every program";
        case PerformanceMonitor::Ram: return "melonadeDS's memory";
        case PerformanceMonitor::GpuMemory: return "The graphics card's memory in use, by every program";
        case PerformanceMonitor::Temperature:
            return !Probe->IsDone ? "" : Probe->Temperature == SystemSources::TemperatureFrom::Cpu ? "From the CPU temperature sensor"
                : Probe->Temperature == SystemSources::TemperatureFrom::Battery ? "From the battery temperature sensor, as the CPU has none"
                : "From the graphics card's temperature sensor, as the CPU has none";
        case PerformanceMonitor::FrameTimeGraph:
            return "The last 4 seconds, with a line at the DS's frame time. Shown with the Full look and the Stacked layout";
        default: return "";
        }
    }

    std::shared_ptr<Availability> Probe;
    bool IsAdjustFocused = false;
    float PreviewHeight = 0;
};

}

std::unique_ptr<Screen> MakePerformanceOverlayScreen()
{
    return std::make_unique<PerformanceOverlayScreen>();
}

}
