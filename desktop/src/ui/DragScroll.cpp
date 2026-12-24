#include "DragScroll.h"

#include <algorithm>
#include <cmath>

#include "imgui_internal.h"

namespace Ui
{

void DragScroll::Cancel()
{
    Gesture.Cancel();
    TargetX = TargetY = Moved = MovedStrip = 0;
    IsMoving = false;
}

DragState DragScroll::Update(const DragFrame& frame)
{
    ImGuiContext& g = *GImGui;
    MovedStrip = 0;
    DragInput input;
    input.IsPressed = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    input.IsDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    input.HasPos = ImGui::IsMousePosValid();
    input.Pos = g.IO.MousePos;
    input.Now = frame.Now;
    input.Scale = frame.Scale;
    input.HasFlick = frame.HasFlick;
    if (input.IsPressed)
    {
        FindTargets();
        input.CanX = TargetX != 0;
        input.CanY = TargetY != 0;
        input.IsOnFlick = Moved != 0 && (TargetX == Moved || TargetY == Moved);
        IsMoving = false;
    }
    DragStep step = Gesture.Update(input);
    if (step.IsDragging)
    {
        // nothing is under the pointer in this frame, so a screen that times its presses itself doesn't take the release for one
        if (g.ActiveId != 0 && g.ActiveIdSource == ImGuiInputSource_Mouse)
            ImGui::ClearActiveID();
        g.HoveredWindow = nullptr;
        // ImGui takes a click on nothing for one that leaves the menus, and drops the focus
        if (input.IsPressed)
            ImGui::SetKeyOwner(ImGuiKey_MouseLeft, ImGuiKeyOwner_Any, ImGuiInputFlags_LockThisFrame);
    }
    if (step.Axis != DragAxis::None)
        Apply(step);
    Strips.clear();
    return {step.IsDragging, Gesture.IsFlicking()};
}

void DragScroll::FindTargets()
{
    TargetX = TargetY = 0;
    ImGuiWindow* hovered = GImGui->HoveredWindow;
    ImVec2 pos = GImGui->IO.MousePos;
    for (const StripPlace& strip : Strips)
    {
        if (hovered && strip.Window == hovered->ID && ImRect(strip.Min, strip.Max).Contains(pos))
            TargetX = strip.Id;
    }
    // from the innermost out; InnerRect leaves out the scroll bars, which are dragged themselves
    for (ImGuiWindow* window = hovered; window; window = window->ParentWindow)
    {
        if ((window->Flags & ImGuiWindowFlags_NoScrollWithMouse) || !window->InnerRect.Contains(pos))
            continue;
        if (!TargetY && window->ScrollMax.y >= 1)
            TargetY = window->ID;
        if (!TargetX && window->ScrollMax.x >= 1 && (window->Flags & ImGuiWindowFlags_HorizontalScrollbar))
            TargetX = window->ID;
    }
}

const DragScroll::StripPlace* DragScroll::FindStrip(ImGuiID id) const
{
    auto found = std::find_if(Strips.begin(), Strips.end(), [id](const StripPlace& strip) { return strip.Id == id; });
    return found == Strips.end() ? nullptr : &*found;
}

bool DragScroll::Read(ImGuiID id, DragAxis axis, float& scroll, float& most) const
{
    if (const StripPlace* strip = FindStrip(id))
    {
        scroll = strip->Scroll;
        most = strip->Most;
        return true;
    }
    const ImGuiWindow* window = ImGui::FindWindowByID(id);
    if (!window || !window->WasActive)
        return false;
    scroll = axis == DragAxis::X ? window->Scroll.x : window->Scroll.y;
    most = axis == DragAxis::X ? window->ScrollMax.x : window->ScrollMax.y;
    return true;
}

void DragScroll::Write(ImGuiID id, DragAxis axis, float scroll)
{
    if (FindStrip(id))
        MovedStrip = id;
    else if (axis == DragAxis::X)
        ImGui::SetScrollX(ImGui::FindWindowByID(id), scroll);
    else
        ImGui::SetScrollY(ImGui::FindWindowByID(id), scroll);
}

void DragScroll::Apply(const DragStep& step)
{
    ImGuiID target = step.Axis == DragAxis::X ? TargetX : TargetY;
    float scroll = 0, most = 0;
    if (!Read(target, step.Axis, scroll, most))
    {
        Cancel();
        return;
    }
    // moved by something else meanwhile, such as the focus or the wheel: a flick ends, and a drag goes on from there
    bool isElsewhere = IsMoving && std::abs(scroll - Position) > 1;
    if (isElsewhere && !step.IsDragging)
    {
        Cancel();
        return;
    }
    if (!IsMoving || isElsewhere)
        Position = scroll;
    IsMoving = true;
    Moved = target;
    float wanted = Position - step.Move;
    Position = std::clamp(wanted, 0.f, std::max(most, 0.f));
    Write(target, step.Axis, Position);
    if (Position != wanted && !step.IsDragging)
        Gesture.Cancel();
}

float DragScroll::Strip(ImGuiID id, ImVec2 min, ImVec2 max, float scroll, float most)
{
    if (id == MovedStrip)
        scroll = std::clamp(Position, 0.f, std::max(most, 0.f));
    if (most >= 1)
        Strips.push_back({id, ImGui::GetCurrentWindow()->ID, min, max, scroll, most});
    return scroll;
}

}
