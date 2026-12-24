// The performance overlay's texts and places, with the app's PerformanceOverlayTextTest and PerformanceOverlayPlacementTest ported
#include "Test.h"

#include <map>
#include <string>

#include "overlay/FrameIntervals.h"
#include "overlay/OverlayText.h"

using namespace Frontend;

namespace
{

// the items as they read on screen
std::string Read(const std::vector<OverlayItem>& items)
{
    std::string text;
    for (const OverlayItem& item : items)
    {
        text += text.empty() ? "" : "|";
        for (const OverlayRun& run : item)
            text += run.Text;
    }
    return text;
}

OverlayValues Everything()
{
    OverlayValues values;
    values.Fps = 60;
    values.OnePercentLowFps = 54;
    values.CpuPercent = 34;
    values.CpuClockMhz = 3200;
    values.CpuTemperatureC = 61;
    values.GpuPercent = 7;
    values.GpuClockMhz = 680;
    values.GpuTemperatureC = 58;
    values.RamKb = 412 * 1024;
    values.SystemUsedKb = 7372 * 1024;
    values.SystemTotalKb = 11366 * 1024;
    values.GpuMemoryKb = 96 * 1024;
    values.BatteryTemperatureC = 36;
    values.TemperatureC = 61;
    return values;
}

bool IsAt(const OverlayBox& box, float x, float y)
{
    return box.X == x && box.Y == y;
}

const OverlayBox WINDOW {0, 0, 1000, 800}, SCREEN {100, 50, 400, 300};

}

TEST(PerformanceOverlay, memoryIsWholeMegabytesAndThenGigabytes)
{
    CHECK(OverlayMemory(0) == "0M");
    CHECK(OverlayMemory(412 * 1024 + 1000) == "412M");
    CHECK(OverlayMemory(999 * 1024) == "999M");
    CHECK(OverlayMemory(1000 * 1024) == "1.0G");
    CHECK(OverlayMemory(1536 * 1024) == "1.5G");
    CHECK(OverlayMemory((int64_t)(12.3 * 1024 * 1024)) == "12.3G");
}

TEST(PerformanceOverlay, clocksAreMegahertzAndThenGigahertz)
{
    CHECK(OverlayClock(680) == "680MHz");
    CHECK(OverlayClock(1000) == "1.0GHz");
    CHECK(OverlayClock(3187) == "3.2GHz");
}

TEST(PerformanceOverlay, eachLookHasItsValues)
{
    CHECK(Read(MakeOverlayItems(Everything(), false, false)) == "60 FPS|1% 54|CPU 34%|GPU 7%|RAM 412M|VRAM 96M|61\xc2\xb0""C");
    CHECK(Read(MakeOverlayItems(Everything(), false, true)) == "FPS  60|1%   54|CPU  34%|GPU  7%|RAM  412M|VRAM 96M|TEMP 61\xc2\xb0""C");
    CHECK(Read(MakeOverlayItems(Everything(), true, false)) == "60 FPS|1% 54|CPU 34% 3.2GHz 61\xc2\xb0""C|GPU 7% 680MHz 58\xc2\xb0""C|RAM 412M|"
        "SYS 7.2G/11.1G|VRAM 96M|BAT 36\xc2\xb0""C");
}

TEST(PerformanceOverlay, whatThereIsNoValueForIsLeftOut)
{
    OverlayValues values;
    CHECK(MakeOverlayItems(values, true, true).empty());
    values.GpuTemperatureC = 58;
    values.SystemUsedKb = 1024;
    CHECK(Read(MakeOverlayItems(values, true, true)) == "GPU  58\xc2\xb0""C");
    CHECK(MakeOverlayItems(values, false, true).empty());
    // a real 0 stays
    values.GpuPercent = 0;
    CHECK(Read(MakeOverlayItems(values, false, false)) == "GPU 0%");
}

TEST(PerformanceOverlay, linesBreakBetweenItems)
{
    OverlayLines lines = BreakOverlayLines({50, 40, 60}, 10, 170, false);
    CHECK_EQ(1, lines.Count);
    CHECK_NEAR(170, lines.Width, 0.01f);
    CHECK_NEAR(110, lines.Places[2].X, 0.01f);
    lines = BreakOverlayLines({50, 40, 60}, 10, 169, false);
    CHECK_EQ(2, lines.Count);
    CHECK_NEAR(100, lines.Width, 0.01f);
    CHECK_EQ(1, lines.Places[2].Line);
    CHECK_NEAR(0, lines.Places[2].X, 0.01f);
    CHECK_EQ(3, BreakOverlayLines({50, 40, 60}, 10, 1000, true).Count);
    CHECK_EQ(2, BreakOverlayLines({500, 40}, 10, 100, false).Count);
    CHECK_EQ(0, BreakOverlayLines({}, 10, 100, false).Count);
}

TEST(PerformanceOverlay, cornersAreInsetFromTheScreensEdges)
{
    CHECK(IsAt(PlaceOverlay(SCREEN, WINDOW, true, true, 200, 30, 10), 110, 60));
    CHECK(IsAt(PlaceOverlay(SCREEN, WINDOW, false, true, 200, 30, 10), 290, 60));
    CHECK(IsAt(PlaceOverlay(SCREEN, WINDOW, true, false, 200, 30, 10), 110, 310));
    CHECK(IsAt(PlaceOverlay(SCREEN, WINDOW, false, false, 200, 30, 10), 290, 310));
}

TEST(PerformanceOverlay, itStaysInsideTheWindow)
{
    // a screen cut by the window's edge, and an overlay wider than the window
    CHECK(IsAt(PlaceOverlay({-50, -20, 1100, 840}, WINDOW, true, true, 200, 30, 10), 0, 0));
    CHECK(IsAt(PlaceOverlay({-50, -20, 1100, 840}, WINDOW, false, false, 200, 30, 10), 800, 770));
    CHECK(IsAt(PlaceOverlay(SCREEN, {0, 0, 100, 800}, false, true, 300, 30, 10), 0, 60));
}

TEST(PerformanceOverlay, theGraphPutsTheDsFrameInTheMiddle)
{
    CHECK_NEAR(0.5f, OverlayGraphHeight(DS_FRAME_MS), 0.001f);
    CHECK_NEAR(1, OverlayGraphHeight(100), 0.001f);
    CHECK_NEAR(0, OverlayGraphHeight(0), 0.001f);
}

TEST(PerformanceOverlay, storedSettingsAreRead)
{
    std::map<std::string, std::string> texts;
    std::map<std::string, bool> flags;
    auto read = [&](int opacity)
    {
        return ReadOverlaySettings([&](const char* key) { return texts[key]; },
            [&](const char* key, bool fallback) { return flags.count(key) ? flags[key] : fallback; }, opacity);
    };
    OverlaySettings settings = read(60);
    CHECK(!settings.IsEnabled && settings.IsOnTopScreen && settings.IsLeft && settings.IsTop);
    CHECK(!settings.Config.IsFull && !settings.Config.IsStacked && !settings.Config.IsGraphShown());
    CHECK(settings.Config.Monitors.Has(PerformanceMonitor::Fps) && !settings.Config.Monitors.Has(PerformanceMonitor::GpuMemory));
    CHECK_NEAR(13, settings.TextSize, 0.01f);
    texts = {{"perf_overlay_screen", "bottom"}, {"perf_overlay_position", "bottom_right"}, {"perf_overlay_look", "full"},
        {"perf_overlay_layout", "stacked"}, {"perf_overlay_text_size", "large"}};
    flags = {{"perf_overlay_enabled", true}, {"perf_overlay_fps", false}};
    settings = read(140);
    CHECK(settings.IsEnabled && !settings.IsOnTopScreen && !settings.IsLeft && !settings.IsTop);
    CHECK(settings.Config.IsGraphShown() && !settings.Config.Monitors.Has(PerformanceMonitor::Fps));
    CHECK_NEAR(16, settings.TextSize, 0.01f);
    CHECK_EQ(100, settings.OpacityPercent);
    texts["perf_overlay_position"] = "middle";
    CHECK(read(60).IsLeft && read(60).IsTop);
}

TEST(FrameIntervals, theOnePercentLowIsTheMeanOfTheSlowest)
{
    std::vector<int64_t> none;
    CHECK_NONE(OnePercentLowFps(none));
    std::vector<int64_t> few = {10'000'000, 20'000'000};
    CHECK_NEAR(50, (float)SOME(OnePercentLowFps(few)), 0.01f);
    std::vector<int64_t> many(200, 10'000'000);
    many[3] = 40'000'000;
    many[150] = 60'000'000;
    CHECK_NEAR(20, (float)SOME(OnePercentLowFps(many)), 0.01f);
}

TEST(FrameIntervals, onlyTheLastSecondsCount)
{
    FrameIntervals intervals(2, 3);
    auto add = [&](std::vector<int64_t> values)
    {
        intervals.AddSecond([&](int64_t* into, size_t room)
        {
            size_t count = std::min(room, values.size());
            std::copy_n(values.begin(), count, into);
            return count;
        });
    };
    add({50'000'000});
    CHECK_NEAR(20, (float)SOME(intervals.OnePercentLow()), 0.01f);
    add({10'000'000, 11'000'000, 12'000'000, 99'000'000});
    add({13'000'000, 14'000'000});
    CHECK_NEAR(71.43f, (float)SOME(intervals.OnePercentLow()), 0.01f);
    std::vector<float> newest = intervals.NewestMs(4);
    CHECK_EQ(4, (int)newest.size());
    CHECK_NEAR(11, newest[0], 0.01f);
    CHECK_NEAR(14, newest[3], 0.01f);
    CHECK_EQ(5, (int)intervals.NewestMs(100).size());
    intervals.Clear();
    CHECK_NONE(intervals.OnePercentLow());
}
