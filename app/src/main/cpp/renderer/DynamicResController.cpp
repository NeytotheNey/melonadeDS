#include "DynamicResController.h"

#include <algorithm>

// The scales the internal resolution setting offers, lowest first
static constexpr int SCALES[] = { 1, 2, 3, 4, 5, 6, 7, 8, 12, 16 };

int DynamicResController::lowerScale(int scale)
{
    int lower = 1;
    for (int step : SCALES)
    {
        if (step >= scale)
            break;
        lower = step;
    }
    return lower;
}

int DynamicResController::higherScale(int scale)
{
    for (int step : SCALES)
    {
        if (step > scale)
            return step;
    }
    return MAX_SCALE;
}

int DynamicResController::floorScale(int userScale)
{
    return std::max((userScale + 1) / 2, 1);
}

int DynamicResController::update(int64_t workNs, int64_t budgetNs)
{
    noteWork(workNs, budgetNs);
    // A step's own frames pay for the switch, so they would fail every probe up
    if (graceFramesLeft > 0)
    {
        graceFramesLeft--;
        return scale;
    }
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
    blockFrames++;
    if (isOver)
        blockOverFrames++;

    if (probeFramesLeft > 0)
    {
        probeFramesLeft--;
        if (isOver && ++probeOverFrames >= PROBE_FAIL_OVER_FRAMES)
        {
            // The step up didn't fit, so the next one waits twice as long
            holdBlocks = std::min(holdBlocks * 2, MAX_HOLD_BLOCKS);
            stepDown();
            return scale;
        }
    }

    if (blockFrames == BLOCK_FRAMES)
        endBlock();

    if (windowOverFrames >= STEP_DOWN_OVER_FRAMES && scale > floor)
    {
        stepDown();
        return scale;
    }

    if (scale < userScale && quietBlocks >= holdBlocks)
        stepUp();
    return scale;
}

void DynamicResController::noteWork(int64_t workNs, int64_t budgetNs)
{
    if (workNs > budgetNs)
        stats.overFrames++;
    stats.maxWorkNs = std::max(stats.maxWorkNs, workNs);
}

void DynamicResController::reset(int newUserScale)
{
    userScale = std::clamp(newUserScale, 1, MAX_SCALE);
    floor = floorScale(userScale);
    scale = userScale;
    clearWindow();
    blockFrames = 0;
    blockOverFrames = 0;
    quietBlocks = 0;
    holdBlocks = START_HOLD_BLOCKS;
    probeFramesLeft = 0;
    probeOverFrames = 0;
    holdCheckBlocksLeft = 0;
    graceFramesLeft = 0;
}

DynamicResController::Stats DynamicResController::takeStats()
{
    Stats taken = stats;
    stats = {};
    return taken;
}

void DynamicResController::clearWindow()
{
    window = 0;
    windowPosition = 0;
    windowOverFrames = 0;
}

void DynamicResController::endBlock()
{
    quietBlocks = blockOverFrames <= QUIET_BLOCK_MAX_OVER_FRAMES ? quietBlocks + 1 : 0;
    blockFrames = 0;
    blockOverFrames = 0;
    if (holdCheckBlocksLeft > 0 && --holdCheckBlocksLeft == 0)
        holdBlocks = START_HOLD_BLOCKS;
}

void DynamicResController::stepDown()
{
    scale = std::max(lowerScale(scale), floor);
    clearWindow();
    blockFrames = 0;
    blockOverFrames = 0;
    quietBlocks = 0;
    probeFramesLeft = 0;
    probeOverFrames = 0;
    holdCheckBlocksLeft = 0;
    graceFramesLeft = GRACE_FRAMES;
    stats.downs++;
}

void DynamicResController::stepUp()
{
    // A user scale the setting doesn't offer is still the top
    scale = std::min(higherScale(scale), userScale);
    blockFrames = 0;
    blockOverFrames = 0;
    quietBlocks = 0;
    probeFramesLeft = PROBE_FRAMES;
    probeOverFrames = 0;
    holdCheckBlocksLeft = holdBlocks;
    graceFramesLeft = GRACE_FRAMES;
    stats.ups++;
}
