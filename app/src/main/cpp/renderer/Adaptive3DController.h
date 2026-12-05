#ifndef ADAPTIVE3DCONTROLLER_H
#define ADAPTIVE3DCONTROLLER_H

#include <cstdint>

/**
 * Picks the 3D scene divisor (GPU::Adaptive3D, 1 to 3) from the emulator thread's work time, one call per frame paced at normal speed: up a step
 * when too many recent frames went over budget, and down a step, as a probe, after a stretch with none. Plain logic, so it can be tested on its
 * own; it never allocates. Emulator thread only.
 *
 * At divisor 1 a frame is over when it took longer than the budget. At divisor 2 and 3 it is over when it took longer than the budget and the
 * mean of it and the frame before is over budget too, so one long drawn frame next to a short skipped one doesn't count, and a spike counts
 * once.
 */
class Adaptive3DController
{
public:
    // The highest divisor (one of every 3 scenes drawn)
    static constexpr int MAX_DIVISOR = 3;
    // Frames in the window the step-up rule counts over frames in
    static constexpr int WINDOW_FRAMES = 60;
    // Over frames in the window that step the divisor up; from 2 to 3 it takes two windows in a row
    static constexpr int STEP_UP_OVER_FRAMES = 12;
    // Frames in a row with no over frame before a step down, at first and after a step down that held (10 s)
    static constexpr int START_HOLD_FRAMES = 600;
    // The most the hold grows to after failed step downs (60 s)
    static constexpr int MAX_HOLD_FRAMES = 3600;
    // Frames after a step down in which PROBE_FAIL_OVER_FRAMES over frames step back up and double the hold
    static constexpr int PROBE_FRAMES = 30;
    static constexpr int PROBE_FAIL_OVER_FRAMES = 2;

    // What happened since the last takeStats(), for the ADAPT3D log line
    struct Stats
    {
        // Frames noted whose work time was over the budget
        uint32_t overFrames = 0;
        // The longest work time noted
        int64_t maxWorkNs = 0;
        uint32_t ups = 0;
        uint32_t downs = 0;
    };

    /**
     * Notes a frame's [workNs] against [budgetNs] and returns the divisor for the next frames.
     */
    int update(int64_t workNs, int64_t budgetNs);

    /**
     * Notes a frame's work time for the stats only, without changing the divisor, for frames update() doesn't see.
     */
    void noteWork(int64_t workNs, int64_t budgetNs);

    /**
     * Back to divisor 1 with an empty window and the starting hold, for when frames stop being paced at normal speed. Keeps the stats.
     */
    void reset();

    int getDivisor() const { return divisor; }

    /**
     * Returns the stats since the last call and zeroes them.
     */
    Stats takeStats();

private:
    bool isOverBudget(int64_t workNs, int64_t budgetNs) const;
    void clearWindow();
    void stepUp();
    void stepDown();

    static_assert(WINDOW_FRAMES <= 64, "the window is one bit per frame in a uint64_t");

    int divisor = 1;
    // One bit per frame of the window, set for an over frame, the next one written at windowPosition; windowOverFrames counts the set bits
    uint64_t window = 0;
    int windowPosition = 0;
    int windowOverFrames = 0;
    // The frames left in which a second full window steps 2 up to 3, after a first one; 0 when none is pending
    int secondWindowFramesLeft = 0;
    // The last frame's work time, for the pair mean at divisor 2 and 3
    int64_t lastWorkNs = 0;
    int framesWithoutOver = 0;
    int holdFrames = START_HOLD_FRAMES;
    // The frames left in the last step down's probe and the over frames seen in it
    int probeFramesLeft = 0;
    int probeOverFrames = 0;
    // The frames the last step down still has to last for its hold, after which the hold goes back to START_HOLD_FRAMES; 0 when none is pending
    int holdCheckFramesLeft = 0;
    Stats stats;
};

#endif //ADAPTIVE3DCONTROLLER_H
