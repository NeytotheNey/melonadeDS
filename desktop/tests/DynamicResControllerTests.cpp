// The app's DynamicResController (app/src/main/cpp/renderer): the ladder of scales and its floor, step down at 12 over frames in 60, step up
// after the hold, the probe and the hold's doubling, the user scale and floor as limits, the grace after a step, and reset
#include <cstdint>

#include "Test.h"
#include "renderer/DynamicResController.h"

namespace Tests
{

// the frame budget the app passes (MelonDSAndroidJNI.cpp's FRAME_DURATION_60FPS_NS)
static constexpr int64_t BUDGET_NS = 1'000'000'000 / 60;
static constexpr int64_t OVER_NS = 20'000'000;
static constexpr int64_t UNDER_NS = 10'000'000;

// feeds [frames] frames of [workNs] and returns the scale after the last one
static int Feed(DynamicResController& controller, int frames, int64_t workNs)
{
    int scale = controller.getScale();
    for (int i = 0; i < frames; i++)
        scale = controller.update(workNs, BUDGET_NS);
    return scale;
}

// feeds the grace frames after a step, over the budget as a switch's frames often are; the controller only counts them in the stats
static void PaySwitch(DynamicResController& controller)
{
    int scale = controller.getScale();
    CHECK_EQ(scale, Feed(controller, DynamicResController::GRACE_FRAMES, OVER_NS));
}

static DynamicResController At(int userScale)
{
    DynamicResController controller;
    controller.reset(userScale);
    return controller;
}

TEST(DynamicResController, theLadderGoesDownByTheSettingsScales)
{
    CHECK_EQ(12, DynamicResController::lowerScale(16));
    CHECK_EQ(8, DynamicResController::lowerScale(12));
    CHECK_EQ(7, DynamicResController::lowerScale(8));
    CHECK_EQ(4, DynamicResController::lowerScale(5));
    CHECK_EQ(3, DynamicResController::lowerScale(4));
    CHECK_EQ(1, DynamicResController::lowerScale(2));
    CHECK_EQ(1, DynamicResController::lowerScale(1));
    // a scale the setting doesn't offer steps to the one below it
    CHECK_EQ(8, DynamicResController::lowerScale(10));
}

TEST(DynamicResController, theLadderGoesUpByTheSettingsScales)
{
    CHECK_EQ(2, DynamicResController::higherScale(1));
    CHECK_EQ(8, DynamicResController::higherScale(7));
    CHECK_EQ(12, DynamicResController::higherScale(8));
    CHECK_EQ(16, DynamicResController::higherScale(12));
    CHECK_EQ(16, DynamicResController::higherScale(16));
}

TEST(DynamicResController, theFloorIsHalfTheUserScaleRoundedUp)
{
    CHECK_EQ(8, DynamicResController::floorScale(16));
    CHECK_EQ(6, DynamicResController::floorScale(12));
    CHECK_EQ(4, DynamicResController::floorScale(8));
    CHECK_EQ(4, DynamicResController::floorScale(7));
    CHECK_EQ(3, DynamicResController::floorScale(5));
    CHECK_EQ(2, DynamicResController::floorScale(4));
    CHECK_EQ(2, DynamicResController::floorScale(3));
    CHECK_EQ(1, DynamicResController::floorScale(2));
    CHECK_EQ(1, DynamicResController::floorScale(1));
}

TEST(DynamicResController, startsAtTheUserScale)
{
    DynamicResController controller = At(16);
    CHECK_EQ(16, controller.getScale());
    CHECK_EQ(16, controller.getUserScale());
    CHECK_EQ(8, controller.getFloorScale());
}

TEST(DynamicResController, stepsDownAtTwelveOverFrames)
{
    DynamicResController controller = At(16);
    CHECK_EQ(16, Feed(controller, 11, OVER_NS));
    CHECK_EQ(12, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, aFrameAtTheBudgetIsNotOver)
{
    DynamicResController controller = At(16);
    CHECK_EQ(16, Feed(controller, 60, BUDGET_NS));
}

TEST(DynamicResController, overFramesWithinSixtyFramesStepDown)
{
    DynamicResController controller = At(8);
    Feed(controller, 11, OVER_NS);
    Feed(controller, 48, UNDER_NS);
    CHECK_EQ(7, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, overFramesOlderThanTheWindowDontCount)
{
    DynamicResController controller = At(8);
    Feed(controller, 11, OVER_NS);
    Feed(controller, 49, UNDER_NS);
    CHECK_EQ(8, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, aStepDownClearsTheWindow)
{
    DynamicResController controller = At(16);
    CHECK_EQ(12, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(12, Feed(controller, 11, OVER_NS));
    CHECK_EQ(8, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, from16ItStopsAtTheFloorOf8)
{
    DynamicResController controller = At(16);
    CHECK_EQ(12, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(8, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(8, Feed(controller, 600, OVER_NS));
}

TEST(DynamicResController, from8ItStepsOneScaleAtATimeToTheFloorOf4)
{
    DynamicResController controller = At(8);
    for (int scale : {7, 6, 5, 4})
    {
        CHECK_EQ(scale, Feed(controller, 12, OVER_NS));
        PaySwitch(controller);
    }
    CHECK_EQ(4, Feed(controller, 600, OVER_NS));
}

TEST(DynamicResController, from4ItStopsAtTheFloorOf2)
{
    DynamicResController controller = At(4);
    CHECK_EQ(3, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(2, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(2, Feed(controller, 600, OVER_NS));
}

TEST(DynamicResController, at1ItNeverMoves)
{
    DynamicResController controller = At(1);
    CHECK_EQ(1, controller.getFloorScale());
    CHECK_EQ(1, Feed(controller, 600, OVER_NS));
    CHECK_EQ(1, Feed(controller, 1200, UNDER_NS));
    CHECK_EQ(0, int(controller.takeStats().downs));
}

TEST(DynamicResController, anOddUserScaleStopsAtItsFloorRoundedUp)
{
    DynamicResController controller = At(5);
    CHECK_EQ(3, controller.getFloorScale());
    CHECK_EQ(4, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(3, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(3, Feed(controller, 600, OVER_NS));
}

TEST(DynamicResController, aUserScaleTheSettingDoesntOfferIsTheTop)
{
    DynamicResController controller = At(10);
    CHECK_EQ(5, controller.getFloorScale());
    CHECK_EQ(8, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(10, Feed(controller, 600, UNDER_NS));
}

TEST(DynamicResController, stepsUpAfterTheHold)
{
    DynamicResController controller = At(16);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(12, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(16, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, stepsUpOneScaleAtATime)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(6, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(7, Feed(controller, 600, UNDER_NS));
    PaySwitch(controller);
    CHECK_EQ(7, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, anOverFrameRestartsTheHold)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    Feed(controller, 599, UNDER_NS);
    Feed(controller, 1, OVER_NS);
    CHECK_EQ(7, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, neverGoesAboveTheUserScale)
{
    DynamicResController controller = At(16);
    CHECK_EQ(16, Feed(controller, 5000, UNDER_NS));
    CHECK_EQ(0, int(controller.takeStats().ups));
}

TEST(DynamicResController, aFailedProbeStepsBackDownAndDoublesTheHold)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(8, Feed(controller, 600, UNDER_NS));
    PaySwitch(controller);
    CHECK_EQ(8, Feed(controller, 1, OVER_NS));
    CHECK_EQ(7, Feed(controller, 1, OVER_NS));

    PaySwitch(controller);
    CHECK_EQ(7, Feed(controller, 1199, UNDER_NS));
    CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, overFramesWithinThirtyFramesFailTheProbe)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    Feed(controller, 600, UNDER_NS);
    PaySwitch(controller);
    Feed(controller, 1, OVER_NS);
    CHECK_EQ(8, Feed(controller, 28, UNDER_NS));
    CHECK_EQ(7, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, overFramesAfterTheProbeDontFailIt)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    Feed(controller, 600, UNDER_NS);
    PaySwitch(controller);
    Feed(controller, 1, OVER_NS);
    Feed(controller, 29, UNDER_NS);
    CHECK_EQ(8, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, theHoldDoublesUpTo3600)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    for (int hold : {600, 1200, 2400, 3600, 3600})
    {
        CHECK_EQ(7, Feed(controller, hold - 1, UNDER_NS));
        CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
        PaySwitch(controller);
        CHECK_EQ(7, Feed(controller, 2, OVER_NS));
        PaySwitch(controller);
    }
}

TEST(DynamicResController, aStepUpThatLastsItsHoldResetsTheHold)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    Feed(controller, 600, UNDER_NS);
    PaySwitch(controller);
    Feed(controller, 2, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(8, Feed(controller, 1200, UNDER_NS));
    PaySwitch(controller);
    Feed(controller, 1200, UNDER_NS);

    CHECK_EQ(7, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(7, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, aStepUpThatEndsBeforeItsHoldKeepsTheHold)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    Feed(controller, 600, UNDER_NS);
    PaySwitch(controller);
    Feed(controller, 2, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(8, Feed(controller, 1200, UNDER_NS));
    PaySwitch(controller);
    Feed(controller, 1000, UNDER_NS);

    CHECK_EQ(7, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(7, Feed(controller, 1199, UNDER_NS));
    CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, resetGoesBackToTheUserScaleAndTheStartingHold)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    Feed(controller, 600, UNDER_NS);
    PaySwitch(controller);
    CHECK_EQ(7, Feed(controller, 2, OVER_NS));

    controller.reset(8);
    CHECK_EQ(8, controller.getScale());
    // the window is empty and the hold is 600 again
    CHECK_EQ(8, Feed(controller, 11, OVER_NS));
    CHECK_EQ(7, Feed(controller, 1, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(7, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, resetTakesANewUserScaleAndItsFloor)
{
    DynamicResController controller = At(16);
    Feed(controller, 24, OVER_NS);
    controller.reset(4);
    CHECK_EQ(4, controller.getScale());
    CHECK_EQ(4, controller.getUserScale());
    CHECK_EQ(2, controller.getFloorScale());
}

TEST(DynamicResController, resetClampsTheUserScale)
{
    DynamicResController controller = At(0);
    CHECK_EQ(1, controller.getScale());
    controller.reset(20);
    CHECK_EQ(16, controller.getScale());
}

TEST(DynamicResController, resetEndsTheGrace)
{
    DynamicResController controller = At(16);
    CHECK_EQ(12, Feed(controller, 12, OVER_NS));
    controller.reset(16);
    CHECK_EQ(16, Feed(controller, 11, OVER_NS));
    CHECK_EQ(12, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, theGraceIsTheSwitchFrameAndTheTenAfterIt)
{
    CHECK_EQ(11, DynamicResController::GRACE_FRAMES);
}

TEST(DynamicResController, overFramesInTheGraceAfterAStepDownDontCount)
{
    DynamicResController controller = At(16);
    CHECK_EQ(12, Feed(controller, 12, OVER_NS));
    // 11 grace frames and 11 more over: 22, but only the 11 after the grace are in the window
    CHECK_EQ(12, Feed(controller, DynamicResController::GRACE_FRAMES + 11, OVER_NS));
    CHECK_EQ(8, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, framesInTheGraceDontCountTowardTheHold)
{
    DynamicResController controller = At(16);
    Feed(controller, 12, OVER_NS);
    Feed(controller, DynamicResController::GRACE_FRAMES, UNDER_NS);
    CHECK_EQ(12, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(16, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, overFramesInTheGraceAfterAStepUpDontFailTheProbe)
{
    DynamicResController controller = At(16);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(16, Feed(controller, 600, UNDER_NS));
    // the switch frame and the slow frames after it: every one over, the probe still holds
    CHECK_EQ(16, Feed(controller, DynamicResController::GRACE_FRAMES, OVER_NS));
    // the probe's 30 frames start after the grace
    CHECK_EQ(16, Feed(controller, 1, OVER_NS));
    CHECK_EQ(12, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, theGraceAfterAStepUpEndsAfterElevenFrames)
{
    DynamicResController controller = At(16);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(16, Feed(controller, 600, UNDER_NS));
    CHECK_EQ(16, Feed(controller, DynamicResController::GRACE_FRAMES - 1, OVER_NS));
    // the grace's last frame, then the first counted one: the second over frame fails the probe
    CHECK_EQ(16, Feed(controller, 1, OVER_NS));
    CHECK_EQ(16, Feed(controller, 1, OVER_NS));
    CHECK_EQ(12, Feed(controller, 1, OVER_NS));
}

TEST(DynamicResController, statsCountOverFramesStepsAndTheLongestWork)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    Feed(controller, 600, UNDER_NS);
    controller.noteWork(30'000'000, BUDGET_NS);
    DynamicResController::Stats stats = controller.takeStats();
    // the grace's frames count in the stats too
    CHECK_EQ(12 + DynamicResController::GRACE_FRAMES + 1, int(stats.overFrames));
    CHECK(stats.maxWorkNs == 30'000'000);
    CHECK_EQ(1, int(stats.downs));
    CHECK_EQ(1, int(stats.ups));
    CHECK_EQ(0, int(controller.takeStats().overFrames));
}

}
