// What a finger or the held mouse button does to a list: a tap, a drag that scrolls or the flick after it; plain logic, tested without ImGui.
#pragma once

#include <vector>

#include "imgui.h"

namespace Ui
{

enum class DragAxis { None, X, Y };

// what a DragGesture sees in one frame; distances are in window points
struct DragInput
{
    bool IsPressed = false; // went down in this frame
    bool IsDown = false;
    bool HasPos = true;     // false without a pointer, as when the window lost its focus
    ImVec2 Pos;
    bool IsOnFlick = false; // a new press is on the list that still moves
    bool CanX = false, CanY = false; // the ways in which something under a new press scrolls
    double Now = 0;                  // seconds
    float Scale = 1;                 // window points in a reference pixel
    bool HasFlick = true;
};

struct DragStep
{
    DragAxis Axis = DragAxis::None;
    float Move = 0;            // how far the content follows the finger
    bool IsDragging = false;   // what is under the finger isn't pressed
};

class DragGesture
{
public:
    DragStep Update(const DragInput& input);
    // the press isn't a drag, whatever comes until the next one
    void Cancel() { *this = {}; }
    bool IsFlicking() const { return Phase == State::Flicking; }

private:
    enum class State { Idle, Pressed, Dragging, Flicking };
    struct Sample { float X, Y; double Time; };

    DragStep Follow(const DragInput& input);
    DragStep Flick(double now, float scale);
    void Lock(ImVec2 moved, float threshold);
    void Release(const DragInput& input);

    State Phase = State::Idle;
    DragAxis Axis = DragAxis::None;
    bool CanX = false, CanY = false;
    ImVec2 Start, Last;
    std::vector<Sample> Samples; // of the last moments, for the flick's speed
    float Speed = 0;             // points a second
    double FlickedAt = 0;
};

}
