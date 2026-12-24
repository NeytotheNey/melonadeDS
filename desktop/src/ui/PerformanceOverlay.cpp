#include "PerformanceOverlay.h"

#include <algorithm>
#include <cmath>

#include "imgui_internal.h"
#include "backends/imgui_impl_opengl3.h"
#include "Settings.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

using namespace Frontend;

// the app's overlay's own sizes and colors, the same in both themes
constexpr float PADDING_X = 9, PADDING_Y = 4, ITEM_GAP = 12, MARGIN = 6;
constexpr float GRAPH_HEIGHT = 28, GRAPH_GAP = 4, GRAPH_MIN_WIDTH = 96;
constexpr ImU32 FPS_COLOR = IM_COL32(0x6E, 0xE7, 0xA0, 0xFF), LABEL_COLOR = IM_COL32(0xBD, 0xBD, 0xBD, 0xFF);
constexpr ImU32 TARGET_COLOR = IM_COL32(255, 255, 255, 96);
constexpr float MONO_EM = MONO_13 / 13;

ImU32 ColorOf(OverlayInk ink)
{
    return ink == OverlayInk::Fps ? FPS_COLOR : ink == OverlayInk::Label ? LABEL_COLOR : IM_COL32_WHITE;
}

}

OverlaySettings ReadOverlay(const Frontend::Settings& settings)
{
    return ReadOverlaySettings([&](const char* key) { return settings.GetString(key, ""); },
        [&](const char* key, bool fallback) { return settings.GetBool(key, fallback); }, settings.GetInt("perf_overlay_opacity", 60));
}

OverlayPanel::OverlayPanel(App& app, const OverlaySettings& settings, const PerformanceSampler::Sample& sample, float mostWidth)
    : Settings(settings), Sample(sample)
{
    float size = settings.TextSize * MONO_EM;
    std::vector<float> widths;
    for (const OverlayItem& item : sample.Items)
    {
        float width = 0;
        for (const OverlayRun& run : item)
            width += TextSize(app, app.Mono, size, run.Text.c_str()).x;
        widths.push_back(width);
    }
    float padding = 2 * app.Px(PADDING_X);
    Lines = BreakOverlayLines(widths, app.Px(ITEM_GAP), mostWidth - padding, settings.Config.IsStacked);
    LineHeight = std::ceil(FontPx(app, app.Mono, size));
    TextHeight = Lines.Count * LineHeight;
    float width = Lines.Width, height = TextHeight;
    if (sample.FrameTimesMs)
    {
        width = std::max(width, app.Px(GRAPH_MIN_WIDTH));
        height += app.Px(GRAPH_HEIGHT) + (Lines.Count > 0 ? app.Px(GRAPH_GAP) : 0);
    }
    Whole = Snap(app, ImVec2(width + padding, height + 2 * app.Px(PADDING_Y)));
}

void OverlayPanel::Draw(App& app, ImDrawList* draw, ImVec2 pos) const
{
    ImVec2 end(pos.x + Whole.x, pos.y + Whole.y);
    FillAt(draw, pos, end, IM_COL32(0, 0, 0, (int)std::lround(Settings.OpacityPercent * 2.55f)));
    float size = FontPx(app, app.Mono, Settings.TextSize * MONO_EM), left = pos.x + app.Px(PADDING_X), top = pos.y + app.Px(PADDING_Y);
    for (size_t i = 0; i < Sample.Items.size(); i++)
    {
        const OverlayLines::Place& place = Lines.Places[i];
        ImVec2 at = Snap(app, ImVec2(left + place.X, top + place.Line * LineHeight));
        for (const OverlayRun& run : Sample.Items[i])
        {
            draw->AddText(app.Mono, size, at, ColorOf(run.Ink), run.Text.c_str());
            // bold, which the font has no cut of
            if (run.Ink == OverlayInk::Fps)
                draw->AddText(app.Mono, size, ImVec2(at.x + 1 / app.PixelsPerPoint(), at.y), ColorOf(run.Ink), run.Text.c_str());
            at.x += app.Mono->CalcTextSizeA(size, FLT_MAX, 0, run.Text.c_str()).x;
        }
    }
    if (Sample.FrameTimesMs)
        DrawGraph(app, draw, ImVec2(left, end.y - app.Px(PADDING_Y + GRAPH_HEIGHT)), ImVec2(end.x - app.Px(PADDING_X), end.y - app.Px(PADDING_Y)));
}

void OverlayPanel::DrawGraph(App& app, ImDrawList* draw, ImVec2 min, ImVec2 max) const
{
    float line = LineWidth(app), middle = Snap(app, (min.y + max.y) / 2);
    FillAt(draw, ImVec2(min.x, middle), ImVec2(max.x, middle + line), TARGET_COLOR);
    // the newest frame is at the right edge
    const std::vector<float>& frames = *Sample.FrameTimesMs;
    float slot = (max.x - min.x) / (OVERLAY_GRAPH_FRAMES - 1), x = max.x - slot * (frames.size() - 1);
    for (size_t i = 0; i < frames.size(); i++)
        draw->PathLineTo(ImVec2(x + i * slot, max.y - OverlayGraphHeight(frames[i]) * (max.y - min.y)));
    draw->PathStroke(FPS_COLOR, line);
}

PerformanceOverlay::~PerformanceOverlay() = default;

void PerformanceOverlay::ApplySettings(const Frontend::Settings& settings)
{
    Settings = ReadOverlay(settings);
    IsStale = true;
    // switched off, also from a menu, which only parks the thread
    if (Sampler && (!Settings.IsEnabled || Settings.Config.Monitors.IsEmpty()))
    {
        Sampler->Leave();
        Sampler.reset();
        Sampled.reset();
        Sample.reset();
        List.reset();
    }
}

bool PerformanceOverlay::Update(bool isGameRunning, const std::optional<ShownScreen>& top, const std::optional<ShownScreen>& bottom)
{
    bool isShown = Settings.IsEnabled && Game && isGameRunning && !Settings.Config.Monitors.IsEmpty();
    if (!isShown)
    {
        if (Sampled)
        {
            // values from before a pause aren't shown again after it
            Sampler->Stop();
            Sampled.reset();
            Sample.reset();
            List.reset();
        }
        return false;
    }
    if (!Sampled || *Sampled != Settings.Config)
    {
        if (!Sampler)
            Sampler = std::make_unique<PerformanceSampler>(*Game);
        Sampler->Start(Settings.Config);
        Sampled = Settings.Config;
    }
    if (std::optional<PerformanceSampler::Sample> sample = Sampler->Take())
    {
        Sample = std::move(sample);
        IsStale = true;
    }
    // the screen it's set to, or the other one where a layout leaves that out
    const std::optional<ShownScreen>& wanted = Settings.IsOnTopScreen ? top : bottom;
    const std::optional<ShownScreen>& target = wanted ? wanted : Settings.IsOnTopScreen ? bottom : top;
    if (target != Target)
    {
        Target = target;
        IsStale = true;
    }
    return IsStale && Sample.has_value();
}

void PerformanceOverlay::Build(App& app)
{
    IsStale = false;
    List.reset();
    if (!Sample || Sample->IsEmpty() || !Target)
        return;
    Density = app.PixelsPerPoint();
    auto boxOf = [&](const LaunchRect& rect) { return OverlayBox {rect.Left / Density, rect.Top / Density, rect.Width() / Density, rect.Height() / Density}; };
    OverlayBox window = boxOf(Target->Window);
    OverlayPanel panel(app, Settings, *Sample, window.W);
    OverlayBox place = PlaceOverlay(boxOf(Target->Screen), window, Settings.IsLeft, Settings.IsTop, panel.Size().x, panel.Size().y, app.Px(MARGIN));

    // a list of its own, as ImGui's frame is the main window's and isn't built with each present
    List = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
    List->_ResetForNewFrame();
    List->_SetPixelDensity(Density);
    List->PushTexture(ImGui::GetIO().Fonts->TexRef);
    DisplaySize = ImVec2(window.W, window.H);
    List->PushClipRect(ImVec2(0, 0), DisplaySize);
    panel.Draw(app, List.get(), Snap(app, ImVec2(place.X, place.Y)));
}

void PerformanceOverlay::Render(LaunchDisplay display) const
{
    if (!List || !Target || Target->Display != display)
        return;
    ImDrawData data;
    data.Valid = true;
    data.DisplaySize = DisplaySize;
    data.FramebufferScale = ImVec2(Density, Density);
    // so letters new in this frame are there
    data.Textures = &ImGui::GetPlatformIO().Textures;
    data.AddDrawList(List.get());
    ImGui_ImplOpenGL3_RenderDrawData(&data);
}

void PerformanceOverlay::Close()
{
    List.reset();
    Sampler.reset();
    Sampled.reset();
}

}
