// The performance overlay's settings, values, texts and places, as the app's ui/emulator/overlay has them; plain logic, tested alone.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Frontend
{

// in the order they're shown; the frame time graph goes under the text, with the Full look and the stacked layout only
enum class PerformanceMonitor { Fps, OnePercentLow, Cpu, Gpu, Ram, GpuMemory, Temperature, FrameTimeGraph, Count };

class MonitorSet
{
public:
    void Set(PerformanceMonitor monitor, bool isOn) { Bits = isOn ? Bits | Bit(monitor) : Bits & ~Bit(monitor); }
    bool Has(PerformanceMonitor monitor) const { return Bits & Bit(monitor); }
    bool IsEmpty() const { return Bits == 0; }
    bool operator==(const MonitorSet&) const = default;

private:
    static unsigned Bit(PerformanceMonitor monitor) { return 1u << (int)monitor; }
    unsigned Bits = 0;
};

// what a sample reads and how its text is laid out; Full adds the clocks, a temperature per unit and the system's memory
struct OverlayConfig
{
    MonitorSet Monitors;
    bool IsFull = false, IsStacked = false;
    bool IsGraphShown() const { return IsFull && IsStacked && Monitors.Has(PerformanceMonitor::FrameTimeGraph); }
    bool operator==(const OverlayConfig&) const = default;
};

struct OverlaySettings
{
    bool IsEnabled = false;
    bool IsOnTopScreen = true;
    bool IsLeft = true, IsTop = true;
    float TextSize = 13;
    int OpacityPercent = 60;
    OverlayConfig Config;
};
// each monitor's switch in the settings
struct OverlaySetting { PerformanceMonitor Monitor; const char* Key; bool IsOnByDefault; };
extern const OverlaySetting OVERLAY_MONITORS[(int)PerformanceMonitor::Count];
// The settings as stored: [text] gives a list's value or "", [flag] a switch; a value that isn't one of a list's is the list's default.
OverlaySettings ReadOverlaySettings(const std::function<std::string(const char* key)>& text, const std::function<bool(const char* key, bool fallback)>& flag,
    int opacityPercent);

// One sample; a value that isn't there is left out of the text.
struct OverlayValues
{
    std::optional<int> Fps, OnePercentLowFps;
    std::optional<int> CpuPercent, CpuClockMhz, CpuTemperatureC;
    std::optional<int> GpuPercent, GpuClockMhz, GpuTemperatureC;
    std::optional<int64_t> RamKb, SystemUsedKb, SystemTotalKb, GpuMemoryKb;
    std::optional<int> BatteryTemperatureC;
    // the Minimal look's one temperature; Full has the ones per unit instead
    std::optional<int> TemperatureC;
};

enum class OverlayInk { Label, Value, Fps };
struct OverlayRun
{
    std::string Text;
    OverlayInk Ink = OverlayInk::Value;
};
// what stays together on a line
using OverlayItem = std::vector<OverlayRun>;
std::vector<OverlayItem> MakeOverlayItems(const OverlayValues& values, bool isFull, bool isStacked);

// whole MB with an M, or from 1000 MB as GB with one decimal and a G
std::string OverlayMemory(int64_t kb);
// whole MHz, or from 1000 MHz as GHz with one decimal
std::string OverlayClock(int mhz);

// where the items go: one a line when stacked, else as many on a line as fit into [most] with [gap] between them
struct OverlayLines
{
    struct Place { int Line = 0; float X = 0; };
    std::vector<Place> Places;
    int Count = 0;
    float Width = 0;
};
OverlayLines BreakOverlayLines(const std::vector<float>& widths, float gap, float most, bool isStacked);

struct OverlayBox { float X = 0, Y = 0, W = 0, H = 0; };
// The top left of a [width] x [height] overlay in its corner of [screen], [margin] in from the edges, kept inside [bounds] where it fits.
OverlayBox PlaceOverlay(const OverlayBox& screen, const OverlayBox& bounds, bool isLeft, bool isTop, float width, float height, float margin);

// the DS's frame time, where the graph's line is; the graph's top is twice that
constexpr float DS_FRAME_MS = 1000 / 59.8261f;
// about 4 seconds at the DS's rate
constexpr int OVERLAY_GRAPH_FRAMES = 240;
// how high a frame time is in the graph, 0 to 1
float OverlayGraphHeight(float frameMs);

// The settings' example, with only the values of [checked] this computer gives.
OverlayValues ExampleOverlayValues(const MonitorSet& checked, const MonitorSet& unavailable);

}
