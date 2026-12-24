// The performance overlay over the running game, in the window that shows its DS screen: drawn once per sample, then shown again with each present.
#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "imgui.h"
#include "LaunchCardLayout.h"
#include "overlay/PerformanceSampler.h"

namespace Frontend { class Settings; }

namespace Ui
{

class App;

// where a DS screen is: its window, that one's size, and its place there, in the drawable's pixels
struct ShownScreen
{
    LaunchDisplay Display = LaunchDisplay::Main;
    LaunchRect Window, Screen;
    bool operator==(const ShownScreen&) const = default;
};

// The box with the texts and the graph, whose sizes [app] scales
class OverlayPanel
{
public:
    OverlayPanel(App& app, const Frontend::OverlaySettings& settings, const Frontend::PerformanceSampler::Sample& sample, float mostWidth);
    // as large as it draws
    ImVec2 Size() const { return Whole; }
    void Draw(App& app, ImDrawList* draw, ImVec2 pos) const;

private:
    void DrawGraph(App& app, ImDrawList* draw, ImVec2 min, ImVec2 max) const;

    const Frontend::OverlaySettings& Settings;
    const Frontend::PerformanceSampler::Sample& Sample;
    Frontend::OverlayLines Lines;
    float LineHeight = 0, TextHeight = 0;
    ImVec2 Whole;
};

Frontend::OverlaySettings ReadOverlay(const Frontend::Settings& settings);

class PerformanceOverlay
{
public:
    ~PerformanceOverlay();

    // the game whose frames it counts; without one there's no overlay
    void SetGame(Frontend::EmulatorThread* game) { Game = game; }
    void ApplySettings(const Frontend::Settings& settings);
    // it's switched on, or still has a run to end
    bool IsOn() const { return Settings.IsEnabled || Sampled; }
    // Each pass while it's on, with the two DS screens' places (none where one isn't shown): whether the menus' frame has to be built to draw it anew.
    bool Update(bool isGameRunning, const std::optional<ShownScreen>& top, const std::optional<ShownScreen>& bottom);
    // in the menus' frame, which may move the letters it uses
    void Build(App& app);
    // over the game in [display]'s window, whose context is current
    void Render(LaunchDisplay display) const;
    // the sampler's thread ended
    void Close();

private:
    Frontend::EmulatorThread* Game = nullptr;
    Frontend::OverlaySettings Settings;
    std::unique_ptr<Frontend::PerformanceSampler> Sampler;
    std::optional<Frontend::OverlayConfig> Sampled;
    std::optional<Frontend::PerformanceSampler::Sample> Sample;
    std::optional<ShownScreen> Target;
    // what Render draws, made for Target
    std::unique_ptr<ImDrawList> List;
    ImVec2 DisplaySize;
    float Density = 1;
    bool IsStale = false;
};

}
