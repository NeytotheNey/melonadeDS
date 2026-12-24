#include "DragGesture.h"

#include <algorithm>
#include <cmath>

namespace Ui
{

namespace
{

// in reference pixels, and those a second
constexpr float THRESHOLD = 12;
constexpr float LEAST_SPEED = 150;
constexpr float MOST_SPEED = 4000;
constexpr float STOP_SPEED = 15;
constexpr double SPEED_SECONDS = 0.1; // the part of a drag that gives its flick the speed
constexpr double SLOWING = 4;         // the speed falls to 1/e in a quarter of a second
constexpr double LONGEST_FRAME = 0.05;

float Along(DragAxis axis, ImVec2 v)
{
    return axis == DragAxis::X ? v.x : v.y;
}

}

DragStep DragGesture::Update(const DragInput& input)
{
    if (input.IsPressed)
    {
        // a press on the list that still moves only stops it; one elsewhere ends the flick and counts
        bool isCaught = Phase == State::Flicking && input.IsOnFlick;
        *this = {};
        if (isCaught || input.CanX || input.CanY)
            Phase = isCaught ? State::Dragging : State::Pressed;
        CanX = input.CanX;
        CanY = input.CanY;
        Start = Last = input.Pos;
    }
    if (Phase == State::Flicking)
        return Flick(input.Now, input.Scale);
    if (!input.HasPos)
        Cancel();
    return Phase == State::Idle ? DragStep() : Follow(input);
}

DragStep DragGesture::Follow(const DragInput& input)
{
    Samples.push_back({input.Pos.x, input.Pos.y, input.Now});
    while (Samples.size() > 2 && input.Now - Samples.front().Time > SPEED_SECONDS)
        Samples.erase(Samples.begin());

    ImVec2 moved(input.Pos.x - Start.x, input.Pos.y - Start.y);
    float threshold = THRESHOLD * input.Scale;
    if (std::max(std::abs(moved.x), std::abs(moved.y)) >= threshold)
        Phase = State::Dragging;
    DragStep step;
    if (Axis != DragAxis::None)
        step.Move = Along(Axis, input.Pos) - Along(Axis, Last);
    else
    {
        Lock(moved, threshold);
        // the content starts from where it is, not a threshold away
        if (Axis != DragAxis::None)
            step.Move = Along(Axis, moved) - std::copysign(threshold, Along(Axis, moved));
    }
    step.Axis = Axis;
    step.IsDragging = Phase == State::Dragging;
    Last = input.Pos;
    if (!input.IsDown)
        Release(input);
    return step;
}

void DragGesture::Lock(ImVec2 moved, float threshold)
{
    // the way it mostly goes, or the only one that scrolls once it has gone far enough that way
    bool isX = CanX && std::abs(moved.x) >= threshold, isY = CanY && std::abs(moved.y) >= threshold;
    if (isX && (!isY || std::abs(moved.x) > std::abs(moved.y)))
        Axis = DragAxis::X;
    else if (isY)
        Axis = DragAxis::Y;
}

void DragGesture::Release(const DragInput& input)
{
    double seconds = input.Now - Samples.front().Time;
    ImVec2 moved(input.Pos.x - Samples.front().X, input.Pos.y - Samples.front().Y);
    float speed = Axis != DragAxis::None && seconds > 0 ? (float)(Along(Axis, moved) / seconds) : 0;
    bool isFlick = input.HasFlick && std::abs(speed) >= LEAST_SPEED * input.Scale;
    Phase = isFlick ? State::Flicking : State::Idle;
    Speed = std::clamp(speed, -MOST_SPEED * input.Scale, MOST_SPEED * input.Scale);
    FlickedAt = input.Now;
}

DragStep DragGesture::Flick(double now, float scale)
{
    double seconds = std::clamp(now - FlickedAt, 0., LONGEST_FRAME);
    FlickedAt = now;
    DragStep step;
    step.Axis = Axis;
    step.Move = (float)(Speed * seconds);
    Speed *= (float)std::exp(-SLOWING * seconds);
    if (std::abs(Speed) < STOP_SPEED * scale)
        Phase = State::Idle;
    return step;
}

}
