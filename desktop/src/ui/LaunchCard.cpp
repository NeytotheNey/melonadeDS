#include "LaunchCard.h"

#include <cmath>

#include "imgui_internal.h"
#include "backends/imgui_impl_opengl3.h"
#include "Crest.h"
#include "GameTint.h"
#include "Library.h"
#include "Ui.h"

namespace Ui
{

namespace
{

constexpr float JOLT = 24;

}

LaunchCard::LaunchCard(const Frontend::LibraryEntry& game, double nowMs)
    : Timeline(nowMs), Crest(MakeCrest(CrestSeed(game))), Tint(game.GameTint ? game.GameTint : ComputeGameTint(game))
{
}

LaunchCard::Look LaunchCard::LookAt(double nowMs) const
{
    float progress = Timeline.Progress(nowMs);
    return progress <= LAUNCH_HOLD_END ? Look() : Look {progress, Timeline.Areas()};
}

bool LaunchCard::NeedsDraw(double nowMs) const
{
    return !HasDrawn || LookAt(nowMs) != Drawn;
}

void LaunchCard::DrawMain(App& app, ImDrawList* draw, double nowMs)
{
    Drawn = LookAt(nowMs);
    HasDrawn = true;
    ImVec2 size = ImGui::GetMainViewport()->Size;
    float density = app.PixelsPerPoint();
    Draw(app, draw, LaunchDisplay::Main, (int)std::lround(size.x * density), (int)std::lround(size.y * density), Drawn.Progress);
}

void LaunchCard::DrawSecond(App& app, int width, int height) const
{
    // ImGui's one frame is the main window's, so this window gets a list and draw data of its own
    ImDrawList list(ImGui::GetDrawListSharedData());
    list._ResetForNewFrame();
    list._SetPixelDensity(app.PixelsPerPoint());
    list.PushTexture(ImGui::GetIO().Fonts->TexRef);
    list.PushClipRect(ImVec2(0, 0), ImVec2((float)width, (float)height));
    Draw(app, &list, LaunchDisplay::Second, width, height, Drawn.Progress);
    float density = app.PixelsPerPoint();
    ImDrawData data;
    data.Valid = true;
    data.DisplaySize = ImVec2(width / density, height / density);
    data.FramebufferScale = ImVec2(density, density);
    data.AddDrawList(&list);
    ImGui_ImplOpenGL3_RenderDrawData(&data);
}

void LaunchCard::Draw(App& app, ImDrawList* draw, LaunchDisplay display, int width, int height, float progress) const
{
    const TerminalColors& c = app.Terminal();
    float density = app.PixelsPerPoint();
    auto at = [density](float x, float y) { return ImVec2(x / density, y / density); };
    if (progress < LAUNCH_OPEN_END)
        draw->AddRectFilled(ImVec2(0, 0), at((float)width, (float)height), c.Ground);
    int jolt = (int)std::lround(app.Px(JOLT) * density), side = LaunchCrestSide(width, height);
    for (const LaunchPiece& piece : LaunchPieces(progress, display, width, height, Drawn.Areas, jolt))
    {
        const LaunchRect& rect = piece.Rect;
        float closed = std::round(rect.Height() / 2.f * LaunchClosedShare(progress));
        ImVec2 min = at((float)rect.Left, rect.Top + closed), max = at((float)rect.Right, rect.Bottom - closed);
        if (min.x >= max.x || min.y >= max.y)
            continue;
        int left = 0, top = 0;
        LaunchCrestOffset(piece, side, left, top);
        draw->PushClipRect(min, max, true);
        draw->AddRectFilled(min, max, Tint);
        DrawCrest(draw, Crest, at((float)left, (float)top), at((float)(left + side), (float)(top + side)), c.OnAccent);
        draw->PopClipRect();
    }
}

}
