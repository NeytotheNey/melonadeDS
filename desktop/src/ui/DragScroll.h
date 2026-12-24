// Scrolls the menus' lists by dragging them with a finger or the left mouse button, as a touch screen has no wheel.
#pragma once

#include <vector>

#include "imgui.h"
#include "DragGesture.h"

namespace Ui
{

class App;

// It finds the scrolling ImGui window under a press by itself, except ones with ImGuiWindowFlags_NoScrollWithMouse.
class DragScroll
{
public:
    // once a frame, after ImGui::NewFrame and before anything is drawn
    void Update(App& app);
    // The press isn't a scroll until the next one: its item is dragged itself (a slider), or its screen is gone.
    void Cancel();
    // For a row that keeps its own sideways scroll: [scroll] of [most], or where a drag in [min, max] has it now. Call it each frame.
    float Strip(ImGuiID id, ImVec2 min, ImVec2 max, float scroll, float most);

private:
    struct StripPlace
    {
        ImGuiID Id = 0, Window = 0;
        ImVec2 Min, Max;
        float Scroll = 0, Most = 0;
    };

    void FindTargets();
    const StripPlace* FindStrip(ImGuiID id) const;
    // where [id] is and how far it goes; false when it isn't drawn any more
    bool Read(ImGuiID id, DragAxis axis, float& scroll, float& most) const;
    void Write(ImGuiID id, DragAxis axis, float scroll);
    void Apply(const DragStep& step);

    DragGesture Gesture;
    ImGuiID TargetX = 0, TargetY = 0; // a window's id, or a strip's
    bool IsMoving = false;            // Position is set
    float Position = 0;               // the scroll with its fraction, which a window's own rounds off
    std::vector<StripPlace> Strips;   // the last frame's
    ImGuiID MovedStrip = 0;
};

}
