// The shared frame pacing (app/src/main/cpp/renderer/FramePacing) from timestamps alone; the clock reads and the sleeps are each frontend's own
#include <cmath>
#include <cstdint>

#include "Test.h"
#include "renderer/FramePacing.h"

namespace Tests
{

namespace
{

constexpr double STEP_60_MS = 1000.0 / 60;
constexpr int64_t PERIOD_120_NS = 8'333'334;
constexpr int64_t PERIOD_60_NS = 2 * PERIOD_120_NS;
constexpr int64_t VSYNC_NS = 1'000'000'000;
// The vsync grid's point for VSYNC_NS, where frames start
constexpr int64_t GRID_NS = VSYNC_NS + VsyncFramePacer::VSYNC_OFFSET_NS;
constexpr int64_t SHORT_WORK_NS = 5'000'000;

bool Near(double expected, double actual)
{
    return std::fabs(expected - actual) <= 1e-6;
}

// The time (ms) [frames] frames take when the caller sleeps off any error over 0, with work times from 0.2 to 0.8 of a step
double RunLimiter(int frames, double stepMs)
{
    double nowMs = 0;
    double error = 0;
    for (int i = 0; i < frames; i++)
    {
        double workMs = stepMs * (0.2 + 0.1 * (i % 7));
        nowMs += workMs;
        addFrameLimitStep(error, stepMs, workMs);
        if (error > 0)
        {
            nowMs += error;
            error = 0;
        }
    }
    return nowMs;
}

// Vsyncs [intervalNs] apart after the tracker's last one
void FeedVsyncs(DisplayVsyncTracker& tracker, int count, int64_t intervalNs)
{
    for (int i = 0; i < count; i++)
        tracker.onVsync(tracker.getLastVsyncNs() + intervalNs);
}

void StartTracker(DisplayVsyncTracker& tracker, int64_t periodNs)
{
    tracker.onVsync(VSYNC_NS);
    FeedVsyncs(tracker, 1, periodNs);
}

// The next frame on a 60 Hz display whose grid has a point at [gridNs]
VsyncFramePacer::FrameSchedule Schedule60(VsyncFramePacer& pacer, int64_t nowNs, int64_t workNs = SHORT_WORK_NS, bool isBufferEnabled = false,
    int64_t gridNs = GRID_NS)
{
    return pacer.scheduleNextFrame(nowNs, gridNs - VsyncFramePacer::VSYNC_OFFSET_NS, PERIOD_60_NS, 1, workNs, isBufferEnabled);
}

VsyncFramePacer::FrameSchedule Schedule120(VsyncFramePacer& pacer, int64_t nowNs, int64_t workNs = SHORT_WORK_NS, bool isBufferEnabled = false,
    int64_t gridNs = GRID_NS)
{
    return pacer.scheduleNextFrame(nowNs, gridNs - VsyncFramePacer::VSYNC_OFFSET_NS, PERIOD_120_NS, 2, workNs, isBufferEnabled);
}

bool Is(const VsyncFramePacer::FrameSchedule& schedule, int64_t startNs, int64_t dueNs, bool isLocked)
{
    return schedule.startNs == startNs && schedule.dueNs == dueNs && schedule.isLocked == isLocked;
}

}

TEST(FrameLimitStep, framesTakeTheirStepAtNormalSpeedAndFastForward)
{
    CHECK(Near(10'000, RunLimiter(600, STEP_60_MS)));
    CHECK(Near(10'000, RunLimiter(1800, STEP_60_MS / 3)));
}

TEST(FrameLimitStep, aLateFrameUnderOneStepIsMadeUp)
{
    double error = 0;
    addFrameLimitStep(error, STEP_60_MS, STEP_60_MS + 4);
    CHECK(Near(-4, error));
    addFrameLimitStep(error, STEP_60_MS, STEP_60_MS - 10);
    CHECK(Near(6, error));
}

TEST(FrameLimitStep, latenessOverOneStepIsDropped)
{
    double error = 0;
    addFrameLimitStep(error, STEP_60_MS, 500);
    CHECK(Near(-STEP_60_MS, error));
    addFrameLimitStep(error, STEP_60_MS, 500);
    CHECK(Near(-STEP_60_MS, error));
}

TEST(FrameLimitStep, theErrorNeverPassesOneStep)
{
    // A caller that doesn't sleep keeps the error for the next frame
    double error = 0;
    addFrameLimitStep(error, STEP_60_MS, STEP_60_MS - 0.4);
    CHECK(Near(0.4, error));
    addFrameLimitStep(error, STEP_60_MS, 0);
    CHECK(Near(STEP_60_MS, error));
}

TEST(FrameLimitStep, aStepUnderOneMillisecondCountsAsOne)
{
    double error = 0;
    addFrameLimitStep(error, 0.25, 0);
    CHECK(Near(1, error));
    addFrameLimitStep(error, 0.25, 500);
    CHECK(Near(-1, error));
}

TEST(DisplayVsyncTracker, thePeriodIsKnownFromTheSecondVsync)
{
    DisplayVsyncTracker tracker;
    CHECK(tracker.getLastVsyncNs() == 0 && tracker.getRefreshPeriodNs() == 0);
    tracker.onVsync(VSYNC_NS);
    CHECK(tracker.getLastVsyncNs() == VSYNC_NS && tracker.getRefreshPeriodNs() == 0);
    tracker.onVsync(VSYNC_NS + PERIOD_60_NS);
    CHECK(tracker.getLastVsyncNs() == VSYNC_NS + PERIOD_60_NS && tracker.getRefreshPeriodNs() == PERIOD_60_NS);
}

TEST(DisplayVsyncTracker, aRepeatedOrOlderVsyncIsIgnored)
{
    DisplayVsyncTracker tracker;
    StartTracker(tracker, PERIOD_60_NS);
    tracker.onVsync(VSYNC_NS + PERIOD_60_NS);
    tracker.onVsync(VSYNC_NS);
    CHECK(tracker.getLastVsyncNs() == VSYNC_NS + PERIOD_60_NS);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_60_NS);
}

TEST(DisplayVsyncTracker, aRepeatedVsyncKeepsTheCountOfANewRate)
{
    DisplayVsyncTracker tracker;
    StartTracker(tracker, PERIOD_60_NS);
    FeedVsyncs(tracker, 2, PERIOD_120_NS);
    FeedVsyncs(tracker, 1, 0);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_60_NS);
    FeedVsyncs(tracker, 1, PERIOD_120_NS);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_120_NS);
}

TEST(DisplayVsyncTracker, aCloseIntervalMovesThePeriodASixteenth)
{
    DisplayVsyncTracker tracker;
    StartTracker(tracker, 16'000'000);
    FeedVsyncs(tracker, 1, 16'160'000);
    CHECK(tracker.getRefreshPeriodNs() == 16'010'000);
}

TEST(DisplayVsyncTracker, missedVsyncsKeepThePeriod)
{
    DisplayVsyncTracker tracker;
    StartTracker(tracker, PERIOD_60_NS);
    FeedVsyncs(tracker, 3, 2 * PERIOD_60_NS);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_60_NS);
    // A normal interval starts the count over
    FeedVsyncs(tracker, 1, PERIOD_60_NS);
    FeedVsyncs(tracker, 3, 2 * PERIOD_60_NS);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_60_NS);
}

TEST(DisplayVsyncTracker, aNewRateIsTakenAfterThreeShorterOrFourLongerIntervals)
{
    DisplayVsyncTracker tracker;
    StartTracker(tracker, PERIOD_60_NS);
    FeedVsyncs(tracker, 2, PERIOD_120_NS);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_60_NS);
    FeedVsyncs(tracker, 1, PERIOD_120_NS);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_120_NS);
    FeedVsyncs(tracker, 3, PERIOD_60_NS);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_120_NS);
    FeedVsyncs(tracker, 1, PERIOD_60_NS);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_60_NS);
}

TEST(DisplayVsyncTracker, intervalsOutsideFourToFiftyMillisecondsNeverCount)
{
    DisplayVsyncTracker tracker;
    StartTracker(tracker, PERIOD_60_NS);
    FeedVsyncs(tracker, 10, 3'999'999);
    FeedVsyncs(tracker, 10, 50'000'001);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_60_NS);
    // A gap also starts the count of a new rate over
    FeedVsyncs(tracker, 2, PERIOD_120_NS);
    FeedVsyncs(tracker, 1, 5'000'000'000);
    FeedVsyncs(tracker, 2, PERIOD_120_NS);
    CHECK(tracker.getRefreshPeriodNs() == PERIOD_60_NS);
}

TEST(VsyncFramePacer, onlyMultiplesOfSixtyHertzUpToFourArePaced)
{
    auto divisorAt = [](double hz) { return VsyncFramePacer::getRefreshDivisor(VSYNC_NS, VSYNC_NS, std::llround(1e9 / hz)); };
    CHECK_EQ(1, divisorAt(60));
    CHECK_EQ(2, divisorAt(120));
    CHECK_EQ(3, divisorAt(180));
    CHECK_EQ(4, divisorAt(240));
    CHECK_EQ(0, divisorAt(300));
    CHECK_EQ(0, divisorAt(90));
    CHECK_EQ(0, divisorAt(30));
    // Within 0.5% of the multiple
    CHECK_EQ(1, divisorAt(59.75));
    CHECK_EQ(0, divisorAt(59.65));
    CHECK_EQ(2, divisorAt(120.5));
    CHECK_EQ(0, divisorAt(120.7));
}

TEST(VsyncFramePacer, thereIsNoPacingWithoutRecentVsyncs)
{
    CHECK_EQ(0, VsyncFramePacer::getRefreshDivisor(VSYNC_NS, 0, PERIOD_60_NS));
    CHECK_EQ(0, VsyncFramePacer::getRefreshDivisor(VSYNC_NS, VSYNC_NS, 0));
    CHECK_EQ(1, VsyncFramePacer::getRefreshDivisor(VSYNC_NS + 100'000'000, VSYNC_NS, PERIOD_60_NS));
    CHECK_EQ(0, VsyncFramePacer::getRefreshDivisor(VSYNC_NS + 100'000'001, VSYNC_NS, PERIOD_60_NS));
}

TEST(VsyncFramePacer, theFirstFrameLocksToTheGridPointJustPassedOrTheNext)
{
    constexpr int64_t quarterNs = PERIOD_60_NS / 4;
    VsyncFramePacer justPassed;
    CHECK(Is(Schedule60(justPassed, GRID_NS + quarterNs), GRID_NS, GRID_NS + PERIOD_60_NS, true));
    VsyncFramePacer next;
    CHECK(Is(Schedule60(next, GRID_NS + quarterNs + 1), GRID_NS + PERIOD_60_NS, GRID_NS + 2 * PERIOD_60_NS, true));
    // The buffer adds one frame period to the due time
    VsyncFramePacer buffered;
    CHECK(Is(Schedule60(buffered, GRID_NS, SHORT_WORK_NS, true), GRID_NS, GRID_NS + 2 * PERIOD_60_NS, true));
}

TEST(VsyncFramePacer, aStartOffTheGridMovesAnEighthBackUpToTwoPercent)
{
    constexpr int64_t nextNs = GRID_NS + PERIOD_60_NS;
    constexpr int64_t maxCorrectionNs = PERIOD_60_NS * 2 / 100;
    auto secondStart = [](int64_t gridShiftNs) {
        VsyncFramePacer pacer;
        Schedule60(pacer, GRID_NS);
        return Schedule60(pacer, GRID_NS + SHORT_WORK_NS, SHORT_WORK_NS, false, GRID_NS + gridShiftNs).startNs;
    };
    CHECK(secondStart(0) == nextNs);
    CHECK(secondStart(800'000) == nextNs + 100'000);
    CHECK(secondStart(-800'000) == nextNs - 100'000);
    CHECK(secondStart(4'000'000) == nextNs + maxCorrectionNs);
    CHECK(secondStart(-4'000'000) == nextNs - maxCorrectionNs);
}

TEST(VsyncFramePacer, aLateFrameKeepsItsStartWithinAQuarterRefreshOrWithTheBuffer)
{
    constexpr int64_t nextNs = GRID_NS + PERIOD_60_NS;
    constexpr int64_t quarterNs = PERIOD_60_NS / 4;
    VsyncFramePacer slightlyLate;
    Schedule60(slightlyLate, GRID_NS);
    CHECK(Is(Schedule60(slightlyLate, nextNs + quarterNs), nextNs, nextNs + PERIOD_60_NS, true));
    // Later than that the frame's vsync is given up
    VsyncFramePacer late;
    Schedule60(late, GRID_NS);
    CHECK(Is(Schedule60(late, nextNs + quarterNs + 1), nextNs + PERIOD_60_NS, nextNs + 2 * PERIOD_60_NS, true));
    VsyncFramePacer buffered;
    Schedule60(buffered, GRID_NS, SHORT_WORK_NS, true);
    CHECK(Is(Schedule60(buffered, nextNs + quarterNs + 1, SHORT_WORK_NS, true), nextNs, nextNs + 2 * PERIOD_60_NS, true));
}

TEST(VsyncFramePacer, twoFramesOverBudgetUnlockUntilOneIsBackOnBudget)
{
    constexpr int64_t overNs = PERIOD_60_NS + 1;
    VsyncFramePacer pacer;
    Schedule60(pacer, GRID_NS);
    CHECK(Is(Schedule60(pacer, GRID_NS + overNs, overNs), GRID_NS + PERIOD_60_NS, GRID_NS + 2 * PERIOD_60_NS, true));
    // Overloaded frames start at once, due on the vsync after the next
    int64_t nowNs = GRID_NS + 2 * overNs;
    CHECK(Is(Schedule60(pacer, nowNs, overNs), nowNs, GRID_NS + 4 * PERIOD_60_NS, false));
    CHECK(Is(Schedule60(pacer, nowNs + PERIOD_60_NS / 2, PERIOD_60_NS / 2), GRID_NS + 3 * PERIOD_60_NS, GRID_NS + 4 * PERIOD_60_NS, true));
}

TEST(VsyncFramePacer, workOfExactlyOneFramePeriodIsOnBudget)
{
    VsyncFramePacer pacer;
    for (int i = 0; i < 3; i++)
        CHECK(Schedule60(pacer, GRID_NS + i * PERIOD_60_NS, PERIOD_60_NS).isLocked);
}

TEST(VsyncFramePacer, aRefreshRateChangeWhileOverBudgetStartsUnlocked)
{
    constexpr int64_t overNs = PERIOD_60_NS + 1;
    VsyncFramePacer pacer;
    Schedule60(pacer, GRID_NS, overNs);
    CHECK(Is(Schedule120(pacer, GRID_NS + overNs, overNs), GRID_NS + overNs, GRID_NS + 2 * PERIOD_60_NS, false));
}

TEST(VsyncFramePacer, aFrameOverOnePeriodLateUnlocks)
{
    VsyncFramePacer pacer;
    Schedule60(pacer, GRID_NS);
    int64_t nowNs = GRID_NS + 2 * PERIOD_60_NS + 1;
    CHECK(Is(Schedule60(pacer, nowNs), nowNs, GRID_NS + 4 * PERIOD_60_NS, false));
}

TEST(VsyncFramePacer, aRefreshRateChangeKeepsTheChainOfStarts)
{
    // 10 ms early, where a new lock would take the 120 Hz grid point before
    constexpr int64_t nextNs = GRID_NS + PERIOD_60_NS;
    VsyncFramePacer pacer;
    Schedule60(pacer, GRID_NS);
    CHECK(Is(Schedule120(pacer, nextNs - 10'000'000), nextNs, nextNs + PERIOD_60_NS, true));
    VsyncFramePacer fresh;
    CHECK(Is(Schedule120(fresh, nextNs - 10'000'000), nextNs - PERIOD_120_NS, nextNs + PERIOD_120_NS, true));
}

TEST(VsyncFramePacer, aRefreshRateChangeTakesAGridPointJustBeforeTheOldTarget)
{
    constexpr int64_t shiftedNs = GRID_NS + PERIOD_60_NS - 100'000;
    VsyncFramePacer pacer;
    Schedule60(pacer, GRID_NS);
    CHECK(Is(Schedule120(pacer, shiftedNs - 10'000'000, SHORT_WORK_NS, false, GRID_NS - 100'000), shiftedNs, shiftedNs + PERIOD_60_NS, true));
}

TEST(VsyncFramePacer, turningTheBufferOffKeepsTheDueTimesInOrder)
{
    VsyncFramePacer pacer;
    CHECK(Schedule120(pacer, GRID_NS, SHORT_WORK_NS, true).dueNs == GRID_NS + 4 * PERIOD_120_NS);
    CHECK(Schedule120(pacer, GRID_NS + SHORT_WORK_NS).dueNs == GRID_NS + 5 * PERIOD_120_NS);
    CHECK(Schedule120(pacer, GRID_NS + PERIOD_60_NS + SHORT_WORK_NS).dueNs == GRID_NS + 6 * PERIOD_120_NS);
}

TEST(VsyncFramePacer, unlockingFromRunningHandsOverOneDueTime)
{
    VsyncFramePacer pacer;
    CHECK(pacer.unlockFromRunning() == 0);
    Schedule60(pacer, GRID_NS);
    CHECK(pacer.unlockFromRunning() == GRID_NS + 2 * PERIOD_60_NS);
    CHECK(pacer.unlockFromRunning() == 0);
}

TEST(VsyncFramePacer, aFrameLongAfterUnlockingLocksToTheGridAgain)
{
    constexpr int64_t laterNs = GRID_NS + 10 * PERIOD_60_NS;
    VsyncFramePacer pacer;
    Schedule60(pacer, GRID_NS);
    pacer.unlock();
    CHECK(Is(Schedule60(pacer, laterNs), laterNs, laterNs + PERIOD_60_NS, true));
}

TEST(FramePacingState, trackedVsyncsGiveEvenlySpacedFrames)
{
    for (int divisor = 1; divisor <= 2; divisor++)
    {
        int64_t refreshPeriodNs = PERIOD_60_NS / divisor;
        DisplayVsyncTracker tracker;
        StartTracker(tracker, refreshPeriodNs);
        FramePacingState pacing;
        int64_t nowNs = tracker.getLastVsyncNs() + VsyncFramePacer::VSYNC_OFFSET_NS;
        int64_t lastStartNs = nowNs - PERIOD_60_NS;
        for (int i = 0; i < 120; i++)
        {
            int64_t startNs = 0;
            CHECK(pacing.schedulePacedFrame(nowNs, tracker.getLastVsyncNs(), tracker.getRefreshPeriodNs(), SHORT_WORK_NS, false, startNs));
            CHECK(startNs == lastStartNs + PERIOD_60_NS);
            CHECK(pacing.nextFrameDueNs == startNs + PERIOD_60_NS);
            CHECK(pacing.isNextFrameLocked);
            CHECK_EQ(divisor, pacing.nextFrameDivisor);
            lastStartNs = startNs;
            nowNs = startNs + SHORT_WORK_NS;
            FeedVsyncs(tracker, divisor, refreshPeriodNs);
        }
    }
}

TEST(FramePacingState, aDisplayThatCannotBePacedChangesNothing)
{
    FramePacingState pacing;
    int64_t startNs = 0;
    CHECK(pacing.schedulePacedFrame(GRID_NS, VSYNC_NS, PERIOD_60_NS, SHORT_WORK_NS, false, startNs));
    CHECK(!pacing.schedulePacedFrame(GRID_NS + SHORT_WORK_NS, VSYNC_NS, 11'111'111, SHORT_WORK_NS, false, startNs));
    CHECK(startNs == GRID_NS);
    CHECK(pacing.nextFrameDueNs == GRID_NS + PERIOD_60_NS);
    CHECK(pacing.isNextFrameLocked);
    CHECK_EQ(1, pacing.nextFrameDivisor);
}

TEST(FramePacingState, resetMakesTheNextFrameUnpaced)
{
    FramePacingState pacing;
    int64_t startNs = 0;
    CHECK(pacing.schedulePacedFrame(GRID_NS, VSYNC_NS, PERIOD_60_NS, SHORT_WORK_NS, false, startNs));
    pacing.reset(VSYNC_NS);
    CHECK(pacing.nextFrameDueNs == VSYNC_NS);
    CHECK(!pacing.isNextFrameLocked);
    CHECK_EQ(0, pacing.nextFrameDivisor);
}

}
