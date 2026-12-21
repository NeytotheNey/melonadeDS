// The app's DynamicResController (app/src/main/cpp/renderer): the ladder of scales and its floor, step down at 12 over frames in 60, step up
// after the hold of quiet blocks, the probe and the hold's doubling, the user scale and floor as limits, the grace after a step, and reset,
// then replays of the Pixel 8's work times at 12x in NSMB's 2D level and on its map
#include <cstdint>

#include "DynamicResReplayTraces.h"
#include "Test.h"
#include "renderer/DynamicResController.h"

namespace Tests
{

// the frame budget the app passes for a 60 fps game (MelonDSAndroidJNI.cpp's getTargetFrameDurationNs())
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

// feeds [blocks] blocks of [overFrames] OVER_NS frames then UNDER_NS frames and returns the scale after the last one
static int FeedBlocks(DynamicResController& controller, int blocks, int overFrames)
{
    int scale = controller.getScale();
    for (int i = 0; i < blocks; i++)
    {
        Feed(controller, overFrames, OVER_NS);
        scale = Feed(controller, DynamicResController::BLOCK_FRAMES - overFrames, UNDER_NS);
    }
    return scale;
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

TEST(DynamicResController, theHoldIsTenBlocksOfSixtyFrames)
{
    CHECK_EQ(60, DynamicResController::BLOCK_FRAMES);
    CHECK_EQ(10, DynamicResController::START_HOLD_BLOCKS);
    CHECK_EQ(60, DynamicResController::MAX_HOLD_BLOCKS);
}

TEST(DynamicResController, aBlockWithTwoOverFramesIsQuiet)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(7, FeedBlocks(controller, 9, 2));
    CHECK_EQ(7, Feed(controller, 2, OVER_NS));
    CHECK_EQ(7, Feed(controller, 57, UNDER_NS));
    // the tenth quiet block ends
    CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, aBlockWithThreeOverFramesRestartsTheHold)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(7, FeedBlocks(controller, 9, 0));
    CHECK_EQ(7, FeedBlocks(controller, 1, 3));
    CHECK_EQ(7, FeedBlocks(controller, 9, 0));
    CHECK_EQ(7, Feed(controller, 59, UNDER_NS));
    CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, overFramesInTwoBlocksCountInEachBlockOnly)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    // 2 over frames at the end of the first block and 2 at the start of the second: 4 in 60 frames, but both blocks are quiet
    Feed(controller, 58, UNDER_NS);
    Feed(controller, 4, OVER_NS);
    CHECK_EQ(7, Feed(controller, 58 + 8 * 60 - 1, UNDER_NS));
    CHECK_EQ(8, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, aStepDownRestartsTheHoldAndTheBlock)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    CHECK_EQ(7, FeedBlocks(controller, 9, 0));
    CHECK_EQ(7, Feed(controller, 30, UNDER_NS));
    CHECK_EQ(6, Feed(controller, 12, OVER_NS));
    PaySwitch(controller);
    CHECK_EQ(6, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(7, Feed(controller, 1, UNDER_NS));
}

TEST(DynamicResController, overFramesInTheGraceDontCountInABlock)
{
    DynamicResController controller = At(16);
    CHECK_EQ(12, Feed(controller, 12, OVER_NS));
    // 11 over grace frames and 2 more: only the 2 are in the first block, so it is quiet
    PaySwitch(controller);
    Feed(controller, 2, OVER_NS);
    CHECK_EQ(12, Feed(controller, 597, UNDER_NS));
    CHECK_EQ(16, Feed(controller, 1, UNDER_NS));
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

TEST(DynamicResController, theHoldDoublesUpToSixtyBlocks)
{
    DynamicResController controller = At(8);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    for (int holdBlocks : {10, 20, 40, 60, 60})
    {
        // quiet blocks with 2 over frames each, then the last block's last frame
        CHECK_EQ(7, FeedBlocks(controller, holdBlocks - 1, 2));
        CHECK_EQ(7, Feed(controller, 2, OVER_NS));
        CHECK_EQ(7, Feed(controller, DynamicResController::BLOCK_FRAMES - 3, UNDER_NS));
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
    // the step down comes on counted frame 1199, one frame before the 20-block hold ends, so the hold stays 20 blocks
    Feed(controller, 1187, UNDER_NS);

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
    // the window is empty and the hold is 10 blocks again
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

// The run's start: auto at 16x stepped down to 12x on the map and paid the switch
static DynamicResController SteppedDownTo12()
{
    DynamicResController controller = At(16);
    Feed(controller, 12, OVER_NS);
    PaySwitch(controller);
    return controller;
}

// Feeds [trace] until the first scale change and returns the frame it happened at, or -1 when the scale never changed
static int ReplayToFirstStep(DynamicResController& controller, const int32_t* trace, int frames)
{
    int before = controller.getScale();
    for (int i = 0; i < frames; i++)
    {
        if (controller.update(trace[i] * int64_t(1000), BUDGET_NS) != before)
            return i;
    }
    return -1;
}

// Arm C's state at the level: one probe up on the map failed (at 70 s), so the hold is 20 blocks. The level's longest stretch with no over
// frame is 1140 frames, under the 1200 a hold of 20 needed before blocks, so the run never stepped up. Only the step up is asserted: the
// trace has no 16x frames for the probe after it
TEST(DynamicResController, replayOfTheNsmbLevelStepsUp)
{
    DynamicResController controller = SteppedDownTo12();
    CHECK_EQ(16, Feed(controller, 600, UNDER_NS));
    PaySwitch(controller);
    CHECK_EQ(12, Feed(controller, 2, OVER_NS));
    PaySwitch(controller);

    int stepFrame = ReplayToFirstStep(controller, REPLAY_LEVEL_12X_WORK_US, REPLAY_LEVEL_12X_FRAMES);
    CHECK_EQ(16, controller.getScale());
    CHECK_EQ(1499, stepFrame);
}

// Arm D on the map at 12x, with the hold at 10 blocks as in the run (no probe yet). The run never stepped up there: its longest stretch
// with no over frame is 415 frames. The trace has no 16x frames, so the replay stops at the step up: fed in their place, the rest of the
// 12x trace passes the probe, which says nothing about 16x (run 1 put the map at 16x near 30 fps, where the probe fails)
TEST(DynamicResController, replayOfTheNsmbMapStepsUp)
{
    DynamicResController controller = SteppedDownTo12();
    int stepFrame = ReplayToFirstStep(controller, REPLAY_MAP_12X_WORK_US, REPLAY_MAP_12X_FRAMES);
    CHECK_EQ(16, controller.getScale());
    CHECK_EQ(599, stepFrame);
}

}
