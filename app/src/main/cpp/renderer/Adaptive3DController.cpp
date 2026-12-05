#include "Adaptive3DController.h"

#include <algorithm>

int Adaptive3DController::update(int64_t workNs, int64_t budgetNs)
{
    noteWork(workNs, budgetNs);
    bool isOver = isOverBudget(workNs, budgetNs);
    lastWorkNs = workNs;

    uint64_t bit = uint64_t(1) << windowPosition;
    if (window & bit)
        windowOverFrames--;
    if (isOver)
    {
        window |= bit;
        windowOverFrames++;
    }
    else
    {
        window &= ~bit;
    }
    windowPosition = (windowPosition + 1) % WINDOW_FRAMES;
    framesWithoutOver = isOver ? 0 : framesWithoutOver + 1;

    if (probeFramesLeft > 0)
    {
        probeFramesLeft--;
        if (isOver && ++probeOverFrames >= PROBE_FAIL_OVER_FRAMES)
        {
            // The step down didn't fit, so the next one waits twice as long
            holdFrames = std::min(holdFrames * 2, MAX_HOLD_FRAMES);
            stepUp();
            return divisor;
        }
    }

    if (holdCheckFramesLeft > 0 && --holdCheckFramesLeft == 0)
        holdFrames = START_HOLD_FRAMES;

    if (windowOverFrames >= STEP_UP_OVER_FRAMES && divisor < MAX_DIVISOR)
    {
        // One bad second at divisor 2 isn't a sign that the scene needs 3, so 2 to 3 takes two windows in a row
        if (divisor == 1 || secondWindowFramesLeft > 0)
        {
            stepUp();
            return divisor;
        }
        clearWindow();
        secondWindowFramesLeft = WINDOW_FRAMES;
    }
    else if (secondWindowFramesLeft > 0)
    {
        secondWindowFramesLeft--;
    }

    if (divisor > 1 && framesWithoutOver >= holdFrames)
        stepDown();
    return divisor;
}

void Adaptive3DController::noteWork(int64_t workNs, int64_t budgetNs)
{
    if (workNs > budgetNs)
        stats.overFrames++;
    stats.maxWorkNs = std::max(stats.maxWorkNs, workNs);
}

void Adaptive3DController::reset()
{
    divisor = 1;
    clearWindow();
    lastWorkNs = 0;
    framesWithoutOver = 0;
    holdFrames = START_HOLD_FRAMES;
    probeFramesLeft = 0;
    probeOverFrames = 0;
    holdCheckFramesLeft = 0;
}

Adaptive3DController::Stats Adaptive3DController::takeStats()
{
    Stats taken = stats;
    stats = {};
    return taken;
}

bool Adaptive3DController::isOverBudget(int64_t workNs, int64_t budgetNs) const
{
    // A skipped scene makes the frame after a drawn one short, so above divisor 1 a long frame only counts when its pair is over budget too;
    // the frame itself must be over as well, so one spike counts once and not in both its pairs
    if (divisor == 1)
        return workNs > budgetNs;
    return workNs > budgetNs && workNs + lastWorkNs > 2 * budgetNs;
}

void Adaptive3DController::clearWindow()
{
    window = 0;
    windowPosition = 0;
    windowOverFrames = 0;
    secondWindowFramesLeft = 0;
}

void Adaptive3DController::stepUp()
{
    divisor = std::min(divisor + 1, MAX_DIVISOR);
    clearWindow();
    framesWithoutOver = 0;
    probeFramesLeft = 0;
    probeOverFrames = 0;
    holdCheckFramesLeft = 0;
    stats.ups++;
}

void Adaptive3DController::stepDown()
{
    divisor--;
    framesWithoutOver = 0;
    probeFramesLeft = PROBE_FRAMES;
    probeOverFrames = 0;
    holdCheckFramesLeft = holdFrames;
    stats.downs++;
}
