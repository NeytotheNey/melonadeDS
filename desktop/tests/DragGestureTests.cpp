// The drag that scrolls the menus' lists: what is a tap, a drag and a flick
#include "Test.h"

#include "ui/DragGesture.h"

using namespace Ui;

namespace
{

constexpr double FRAME = 1 / 60.;

// a finger on a list, one frame at a time
struct Finger
{
    DragGesture Gesture;
    DragInput Input;

    explicit Finger(bool canX = false, bool canY = true, float scale = 1)
    {
        Input.CanX = canX;
        Input.CanY = canY;
        Input.Scale = scale;
        Input.Pos = ImVec2(100, 100);
        Input.Now = 5;
    }
    DragStep Next(bool isPressed, bool isDown)
    {
        Input.Now += FRAME;
        Input.IsPressed = isPressed;
        Input.IsDown = isDown;
        return Gesture.Update(Input);
    }
    DragStep Press() { return Next(true, true); }
    DragStep Move(float x, float y)
    {
        Input.Pos = ImVec2(Input.Pos.x + x, Input.Pos.y + y);
        return Next(false, true);
    }
    DragStep Release() { return Next(false, false); }
    // [frames] of the flick; returns how far it went
    float Coast(int frames)
    {
        float sum = 0;
        for (int i = 0; i < frames; i++)
            sum += Next(false, false).Move;
        return sum;
    }
};

}

namespace Tests
{

TEST(DragGesture, aTapIsNoDrag)
{
    Finger finger;
    CHECK(!finger.Press().IsDragging);
    CHECK(!finger.Move(5, 11).IsDragging);
    DragStep step = finger.Release();
    CHECK(!step.IsDragging);
    CHECK(step.Axis == DragAxis::None);
    CHECK(!finger.Gesture.IsFlicking());
}

TEST(DragGesture, pastTheThresholdTheListFollowsWithoutAJump)
{
    Finger finger;
    finger.Press();
    DragStep step = finger.Move(0, -15);
    CHECK(step.IsDragging);
    CHECK(step.Axis == DragAxis::Y);
    CHECK_NEAR(-3, step.Move, 0.001);
    CHECK_NEAR(-20, finger.Move(4, -20).Move, 0.001);
    CHECK_NEAR(7, finger.Move(-90, 7).Move, 0.001);
    // still a drag back where it started, and in the frame that lets go
    CHECK(finger.Move(0, 28).IsDragging);
    CHECK(finger.Release().IsDragging);
    CHECK(!finger.Next(false, false).IsDragging);
}

TEST(DragGesture, theThresholdGrowsWithTheWindow)
{
    Finger finger(false, true, 2);
    finger.Press();
    CHECK(!finger.Move(0, 20).IsDragging);
    CHECK(finger.Move(0, 5).IsDragging);
}

TEST(DragGesture, aDragAcrossTheListScrollsNothingButIsNoPress)
{
    Finger finger;
    finger.Press();
    DragStep step = finger.Move(30, 2);
    CHECK(step.IsDragging);
    CHECK(step.Axis == DragAxis::None);
    // until it turns
    CHECK(finger.Move(0, 14).Axis == DragAxis::Y);
}

TEST(DragGesture, theWayItMostlyGoesPicksWhatScrolls)
{
    Finger across(true, true);
    across.Press();
    CHECK(across.Move(-30, 14).Axis == DragAxis::X);
    CHECK(across.Move(0, 60).Axis == DragAxis::X);
    Finger down(true, true);
    down.Press();
    CHECK(down.Move(14, 30).Axis == DragAxis::Y);
}

TEST(DragGesture, aPressWhereNothingScrollsStaysAPress)
{
    Finger finger(false, false);
    finger.Press();
    CHECK(!finger.Move(0, 200).IsDragging);
    CHECK(!finger.Release().IsDragging);
}

TEST(DragGesture, aCancelledPressStaysOneUntilTheNext)
{
    Finger finger;
    finger.Press();
    finger.Gesture.Cancel();
    CHECK(!finger.Move(0, 100).IsDragging);
    finger.Release();
    finger.Press();
    CHECK(finger.Move(0, 100).IsDragging);
}

TEST(DragGesture, aFlickGoesOnSlowsDownAndEnds)
{
    Finger finger;
    finger.Press();
    for (int i = 0; i < 6; i++)
        finger.Move(0, -20);
    finger.Release();
    CHECK(finger.Gesture.IsFlicking());
    float first = finger.Coast(10), second = finger.Coast(10);
    CHECK(first < second);
    CHECK(second < 0);
    CHECK(!finger.Next(false, false).IsDragging);
    finger.Coast(180);
    CHECK(!finger.Gesture.IsFlicking());
}

TEST(DragGesture, aHeldOrSlowReleaseAndEffectsOffHaveNoFlick)
{
    Finger held;
    held.Press();
    held.Move(0, -80);
    for (int i = 0; i < 8; i++)
        held.Move(0, 0);
    held.Release();
    CHECK(!held.Gesture.IsFlicking());

    Finger still;
    still.Input.HasFlick = false;
    still.Press();
    still.Move(0, -80);
    still.Move(0, -80);
    still.Release();
    CHECK(!still.Gesture.IsFlicking());
}

TEST(DragGesture, aPressOnTheFlickedListOnlyStopsIt)
{
    Finger finger;
    finger.Press();
    finger.Move(0, -40);
    finger.Move(0, -40);
    finger.Release();
    finger.Coast(2);
    finger.Input.IsOnFlick = true;
    CHECK(finger.Press().IsDragging);
    CHECK(finger.Release().IsDragging);
    CHECK(!finger.Gesture.IsFlicking());
    CHECK(!finger.Press().IsDragging);
}

TEST(DragGesture, aPressElsewhereEndsTheFlickAndCounts)
{
    Finger finger;
    finger.Press();
    finger.Move(0, -40);
    finger.Move(0, -40);
    finger.Release();
    finger.Input.CanY = false;
    CHECK(!finger.Press().IsDragging);
    CHECK(!finger.Release().IsDragging);
    CHECK(!finger.Gesture.IsFlicking());
}

TEST(DragGesture, aLostPointerEndsTheDragWhereItIs)
{
    Finger finger;
    finger.Press();
    finger.Move(0, -40);
    finger.Input.HasPos = false;
    finger.Input.Pos = ImVec2(-3e38f, -3e38f);
    DragStep step = finger.Release();
    CHECK(step.Axis == DragAxis::None);
    CHECK_NEAR(0, step.Move, 0);
    CHECK(!finger.Gesture.IsFlicking());
}

}
