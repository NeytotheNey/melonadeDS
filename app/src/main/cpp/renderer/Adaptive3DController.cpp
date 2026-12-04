#include "Adaptive3DController.h"

#include <algorithm>

int Adaptive3DController::update(int64_t workNs, int64_t budgetNs)
{
    noteWork(workNs, budgetNs);
    bool isOver = workNs > budgetNs;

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
        stepUp();
        return divisor;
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
    window = 0;
    windowPosition = 0;
    windowOverFrames = 0;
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

void Adaptive3DController::stepUp()
{
    divisor = std::min(divisor + 1, MAX_DIVISOR);
    window = 0;
    windowOverFrames = 0;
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
