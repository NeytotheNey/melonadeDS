// The app's Adaptive3DController (app/src/main/cpp/renderer): step up, two windows from 2 to 3, step down after the hold, the probe and the
// hold's doubling, the pair mean above divisor 1, the divisor's limits and reset, then a replay of the Pixel 8's work times on the NSMB map
#include <algorithm>
#include <cstdint>

#include "Adaptive3DReplayTraces.h"
#include "Test.h"
#include "renderer/Adaptive3DController.h"

namespace Tests
{

// the frame budget the app passes (MelonDSAndroidJNI.cpp's FRAME_DURATION_60FPS_NS)
static constexpr int64_t BUDGET_NS = 1'000'000'000 / 60;
// Above divisor 1 an OVER_NS frame after an UNDER_NS frame isn't over (their mean is 15 ms); after another OVER_NS frame it is
static constexpr int64_t OVER_NS = 20'000'000;
static constexpr int64_t UNDER_NS = 10'000'000;
// long enough that its mean with the UNDER_NS frame before it is over (20 ms)
static constexpr int64_t LONG_NS = 30'000'000;

// feeds [frames] frames of [workNs] and returns the divisor after the last one
static int Feed(Adaptive3DController& controller, int frames, int64_t workNs)
{
    int divisor = controller.getDivisor();
    for (int i = 0; i < frames; i++)
        divisor = controller.update(workNs, BUDGET_NS);
    return divisor;
}

// feeds [pairs] pairs of an UNDER_NS frame and an OVER_NS frame and returns the divisor after the last one
static int FeedUnderOverPairs(Adaptive3DController& controller, int pairs)
{
    int divisor = controller.getDivisor();
    for (int i = 0; i < pairs; i++)
    {
        controller.update(UNDER_NS, BUDGET_NS);
        divisor = controller.update(OVER_NS, BUDGET_NS);
    }
    return divisor;
}

TEST(Adaptive3DController, startsAtDivisorOne)
{
    Adaptive3DController controller;
    CHECK_EQ(1, controller.getDivisor());
}

TEST(Adaptive3DController, stepsUpAtTwelveOverFrames)
{
    Adaptive3DController controller;
    CHECK_EQ(1, Feed(controller, 11, OVER_NS));
    CHECK_EQ(2, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, aFrameAtTheBudgetIsNotOver)
{
    Adaptive3DController controller;
    CHECK_EQ(1, Feed(controller, 60, BUDGET_NS));
}

TEST(Adaptive3DController, overFramesWithinSixtyFramesStepUp)
{
    Adaptive3DController controller;
    Feed(controller, 11, OVER_NS);
    Feed(controller, 48, UNDER_NS);
    CHECK_EQ(2, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, overFramesOlderThanTheWindowDontCount)
{
    Adaptive3DController controller;
    Feed(controller, 11, OVER_NS);
    Feed(controller, 49, UNDER_NS);
    // the first over frame leaves the window as this one comes in
    CHECK_EQ(1, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, aStepUpClearsTheWindow)
{
    Adaptive3DController controller;
    CHECK_EQ(2, Feed(controller, 12, OVER_NS));
    // with the step up's 12 over frames still in the window, the first over frame at divisor 2 would fill a first window and the twelfth after
    // it a second one; cleared, the twelfth fills the first window and it takes 12 more for the second
    CHECK_EQ(2, Feed(controller, 12, OVER_NS));
    CHECK_EQ(2, Feed(controller, 11, OVER_NS));
    CHECK_EQ(3, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, twoToThreeTakesTwoWindowsInARow)
{
    Adaptive3DController controller;
    CHECK_EQ(2, Feed(controller, 12, OVER_NS));
    CHECK_EQ(2, Feed(controller, 12, OVER_NS));
    CHECK_EQ(2, Feed(controller, 11, OVER_NS));
    CHECK_EQ(3, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, aSecondWindowThatEndsWithinSixtyFramesStepsUpToThree)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    Feed(controller, 12, OVER_NS);
    Feed(controller, 47, UNDER_NS);
    // the first OVER_NS frame after an UNDER_NS one isn't over, so the twelfth over frame is the sixtieth frame after the first window
    CHECK_EQ(2, Feed(controller, 12, OVER_NS));
    CHECK_EQ(3, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, aWindowLaterThanThatIsAFirstWindowAgain)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    Feed(controller, 12, OVER_NS);
    Feed(controller, 48, UNDER_NS);
    CHECK_EQ(2, Feed(controller, 13, OVER_NS));
    CHECK_EQ(2, Feed(controller, 11, OVER_NS));
    CHECK_EQ(3, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, theDivisorStopsAtThree)
{
    Adaptive3DController controller;
    CHECK_EQ(3, Feed(controller, 36, OVER_NS));
    CHECK_EQ(3, Feed(controller, 120, OVER_NS));
}

TEST(Adaptive3DController, stepsDownAfterTheHold)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    CHECK_EQ(2, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(1, Feed(controller, 1, UNDER_NS));
}

TEST(Adaptive3DController, stepsDownOneStepAtATime)
{
    Adaptive3DController controller;
    Feed(controller, 36, OVER_NS);
    CHECK_EQ(2, Feed(controller, 600, UNDER_NS));
    CHECK_EQ(2, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(1, Feed(controller, 1, UNDER_NS));
}

TEST(Adaptive3DController, anOverFrameRestartsTheHold)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    Feed(controller, 599, UNDER_NS);
    Feed(controller, 1, LONG_NS);
    CHECK_EQ(2, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(1, Feed(controller, 1, UNDER_NS));
}

TEST(Adaptive3DController, theDivisorStopsAtOne)
{
    Adaptive3DController controller;
    CHECK_EQ(1, Feed(controller, 1000, UNDER_NS));
}

TEST(Adaptive3DController, atDivisorOneALongFrameNextToAShortOneIsOver)
{
    Adaptive3DController controller;
    CHECK_EQ(1, FeedUnderOverPairs(controller, 11));
    CHECK_EQ(2, FeedUnderOverPairs(controller, 1));
}

TEST(Adaptive3DController, atDivisorTwoALongFrameNextToAShortOneIsNotOver)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    // no step up from the window, and the hold isn't restarted
    CHECK_EQ(2, FeedUnderOverPairs(controller, 299));
    CHECK_EQ(2, Feed(controller, 1, UNDER_NS));
    CHECK_EQ(1, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, atDivisorThreeALongFrameNextToAShortOneIsNotOver)
{
    Adaptive3DController controller;
    Feed(controller, 36, OVER_NS);
    CHECK_EQ(3, FeedUnderOverPairs(controller, 299));
    CHECK_EQ(3, Feed(controller, 1, UNDER_NS));
    CHECK_EQ(2, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, aSpikeAboveDivisorOneCountsOnce)
{
    Adaptive3DController controller;
    Feed(controller, 36, OVER_NS);
    CHECK_EQ(2, Feed(controller, 600, UNDER_NS));
    // the LONG_NS frame's pair with the UNDER_NS frame after it is over budget too, but that frame itself isn't, so the probe sees one over
    // frame and holds
    CHECK_EQ(2, Feed(controller, 1, LONG_NS));
    CHECK_EQ(2, Feed(controller, 29, UNDER_NS));
}

// The phone's step from 2 to 3 (STEP_TO_3_WORK_US): 14 frames over budget, of which 4 are over by the pair rule
TEST(Adaptive3DController, thePhonesStepToThreeIsNotOneWindow)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    for (int i = 0; i < STEP_TO_3_FRAMES; i++)
        CHECK_EQ(2, controller.update(STEP_TO_3_WORK_US[i] * int64_t(1000), BUDGET_NS));

    // the window holds the trace's 4 over frames and no first window is open: 8 LONG_NS frames fill a first window (a step to 3 if one
    // were open), and 12 more a second
    CHECK_EQ(2, Feed(controller, 8, LONG_NS));
    CHECK_EQ(2, Feed(controller, 11, LONG_NS));
    CHECK_EQ(3, Feed(controller, 1, LONG_NS));
}

TEST(Adaptive3DController, aFailedProbeStepsBackUpAndDoublesTheHold)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    CHECK_EQ(1, Feed(controller, 600, UNDER_NS));
    CHECK_EQ(1, Feed(controller, 1, OVER_NS));
    CHECK_EQ(2, Feed(controller, 1, OVER_NS));

    CHECK_EQ(2, Feed(controller, 1199, UNDER_NS));
    CHECK_EQ(1, Feed(controller, 1, UNDER_NS));
}

TEST(Adaptive3DController, overFramesWithinThirtyFramesFailTheProbe)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    Feed(controller, 600, UNDER_NS);
    Feed(controller, 1, OVER_NS);
    CHECK_EQ(1, Feed(controller, 28, UNDER_NS));
    CHECK_EQ(2, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, overFramesAfterTheProbeDontFailIt)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    Feed(controller, 600, UNDER_NS);
    Feed(controller, 1, OVER_NS);
    Feed(controller, 29, UNDER_NS);
    CHECK_EQ(1, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, aFailedProbeFromThreeStepsBackToThreeWithoutTwoWindows)
{
    Adaptive3DController controller;
    Feed(controller, 36, OVER_NS);
    CHECK_EQ(2, Feed(controller, 600, UNDER_NS));
    // at divisor 2 the first OVER_NS frame after an UNDER_NS one isn't over
    CHECK_EQ(2, Feed(controller, 2, OVER_NS));
    CHECK_EQ(3, Feed(controller, 1, OVER_NS));
}

TEST(Adaptive3DController, theHoldDoublesUpTo3600)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    for (int hold : {600, 1200, 2400, 3600, 3600})
    {
        CHECK_EQ(2, Feed(controller, hold - 1, UNDER_NS));
        CHECK_EQ(1, Feed(controller, 1, UNDER_NS));
        CHECK_EQ(2, Feed(controller, 2, OVER_NS));
    }
}

TEST(Adaptive3DController, aStepDownThatLastsItsHoldResetsTheHold)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    Feed(controller, 600, UNDER_NS);
    Feed(controller, 2, OVER_NS);
    CHECK_EQ(1, Feed(controller, 1200, UNDER_NS));
    Feed(controller, 1200, UNDER_NS);

    CHECK_EQ(2, Feed(controller, 12, OVER_NS));
    CHECK_EQ(2, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(1, Feed(controller, 1, UNDER_NS));
}

TEST(Adaptive3DController, aStepDownThatEndsBeforeItsHoldKeepsTheHold)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    Feed(controller, 600, UNDER_NS);
    Feed(controller, 2, OVER_NS);
    CHECK_EQ(1, Feed(controller, 1200, UNDER_NS));
    Feed(controller, 1000, UNDER_NS);

    CHECK_EQ(2, Feed(controller, 12, OVER_NS));
    CHECK_EQ(2, Feed(controller, 1199, UNDER_NS));
    CHECK_EQ(1, Feed(controller, 1, UNDER_NS));
}

TEST(Adaptive3DController, resetGoesBackToDivisorOneAndTheStartingHold)
{
    Adaptive3DController controller;
    Feed(controller, 12, OVER_NS);
    Feed(controller, 600, UNDER_NS);
    CHECK_EQ(2, Feed(controller, 2, OVER_NS));

    controller.reset();
    CHECK_EQ(1, controller.getDivisor());
    CHECK_EQ(2, Feed(controller, 12, OVER_NS));
    CHECK_EQ(2, Feed(controller, 599, UNDER_NS));
    CHECK_EQ(1, Feed(controller, 1, UNDER_NS));
}

TEST(Adaptive3DController, resetEmptiesTheWindow)
{
    Adaptive3DController controller;
    Feed(controller, 11, OVER_NS);
    controller.reset();
    CHECK_EQ(1, Feed(controller, 11, OVER_NS));
    CHECK_EQ(2, Feed(controller, 1, OVER_NS));
}

// Each frame costs what the trace for the current divisor measured at that frame: the full-rate trace at divisor 1, the divisor 2 trace
// above it
TEST(Adaptive3DController, replayOfTheNsmbMap)
{
    Adaptive3DController controller;
    int maxDivisor = 1;
    int lastDownFrame = -1;
    for (int i = 0; i < REPLAY_FRAMES; i++)
    {
        int32_t workUs = controller.getDivisor() == 1 ? REPLAY_OFF_WORK_US[i] : REPLAY_DIV2_WORK_US[i];
        int before = controller.getDivisor();
        int divisor = controller.update(workUs * int64_t(1000), BUDGET_NS);
        maxDivisor = std::max(maxDivisor, divisor);
        if (divisor < before)
        {
            // no probe before 10 s
            CHECK(i >= Adaptive3DController::START_HOLD_FRAMES);
            lastDownFrame = i;
        }
        else if (divisor > before && lastDownFrame >= 0)
        {
            // each probe fails within its 30 frames
            CHECK(i - lastDownFrame <= Adaptive3DController::PROBE_FRAMES);
        }
    }

    // up within a second (frame 55), then step downs at holds of 600 and 1200 frames (frames 655 and 1860) that fail within 5 and 2 frames
    Adaptive3DController::Stats stats = controller.takeStats();
    CHECK_EQ(3, int(stats.ups));
    CHECK_EQ(2, int(stats.downs));
    CHECK_EQ(2, maxDivisor);
}

}
