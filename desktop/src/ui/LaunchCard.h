// A starting game's card: its crest on its tint, which splits at the hinge into the two screens and closes over the game's first frame.
#pragma once

#include "imgui.h"
#include "CrestPattern.h"
#include "LaunchCardLayout.h"

namespace Frontend
{
struct LibraryEntry;
}

namespace Ui
{

class App;

class LaunchCard
{
public:
    LaunchCard(const Frontend::LibraryEntry& game, double nowMs);

    LaunchTimeline Timeline;
    // the card changed since it was drawn last: while it holds and waits nothing is drawn, so the game's start isn't slowed
    bool NeedsDraw(double nowMs) const;
    // over the main window, into this frame's [draw]
    void DrawMain(App& app, ImDrawList* draw, double nowMs);
    // Over the second window, whose context is current and [width] x [height] pixels large, as the main window's was drawn last.
    void DrawSecond(App& app, int width, int height) const;

private:
    void Draw(App& app, ImDrawList* draw, LaunchDisplay display, int width, int height, float progress) const;
    // [Timeline]'s progress and places as drawn; a card that holds looks the same whatever they are
    struct Look
    {
        float Progress = 0;
        std::vector<LaunchArea> Areas;
        bool operator==(const Look&) const = default;
    };
    Look LookAt(double nowMs) const;

    CrestPattern Crest;
    ImU32 Tint;
    Look Drawn;
    bool HasDrawn = false;
};

}
