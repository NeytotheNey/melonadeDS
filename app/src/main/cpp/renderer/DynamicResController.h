#ifndef DYNAMICRESCONTROLLER_H
#define DYNAMICRESCONTROLLER_H

#include <cstdint>

/**
 * Picks the OpenGL or Vulkan renderer's scale from the emulator thread's work time, one call per frame paced at normal speed: down a step when too many
 * recent frames went over budget, and up a step, as a probe, after a stretch of quiet blocks. It stays between the user's scale and the
 * floor, half of it rounded up. Plain logic, so it can be tested on its own; it never allocates. Emulator thread only.
 *
 * The steps are the scales the setting offers (1 to 8, 12, 16), and a frame is over when it took longer than the budget.
 *
 * The hold counts in blocks of BLOCK_FRAMES counted frames; grace frames are not counted. A block with at most QUIET_BLOCK_MAX_OVER_FRAMES
 * over frames is quiet and adds one to the hold count; any other block sets the count to 0. The scale steps up when the count reaches the
 * hold's length in blocks, so a few over frames, which a lower scale may not remove, don't stop the step up. A step and reset() start a new
 * block and a new count.
 *
 * A step up survives its hold when, after its grace, the hold's length in blocks (quiet or not) ends with no step down: that many times
 * BLOCK_FRAMES counted frames. The hold then goes back to START_HOLD_BLOCKS.
 */
class DynamicResController
{
public:
    // The highest scale the setting offers
    static constexpr int MAX_SCALE = 16;
    // Frames in the window the step-down rule counts over frames in
    static constexpr int WINDOW_FRAMES = 60;
    // Over frames in the window that step the scale down
    static constexpr int STEP_DOWN_OVER_FRAMES = 12;
    // Frames in a block of the hold
    static constexpr int BLOCK_FRAMES = 60;
    // The most over frames a quiet block has
    static constexpr int QUIET_BLOCK_MAX_OVER_FRAMES = 2;
    // Quiet blocks in a row before a step up, at first and after a step up that held (600 frames, 10 s)
    static constexpr int START_HOLD_BLOCKS = 10;
    // The most the hold grows to after failed step ups (3600 frames, 60 s)
    static constexpr int MAX_HOLD_BLOCKS = 60;
    // Frames after a step up's grace in which PROBE_FAIL_OVER_FRAMES over frames step back down and double the hold
    static constexpr int PROBE_FRAMES = 30;
    static constexpr int PROBE_FAIL_OVER_FRAMES = 2;
    // Frames after a step that update() notes for the stats only: the frame the new scale is applied in and the 10 after it, which pay for the
    // switch
    static constexpr int GRACE_FRAMES = 11;

    // What happened since the last takeStats(), for the DYNRES log line
    struct Stats
    {
        // Frames noted whose work time was over the budget
        uint32_t overFrames = 0;
        // The longest work time noted
        int64_t maxWorkNs = 0;
        uint32_t downs = 0;
        uint32_t ups = 0;
    };

    // The next scale below [scale] that the setting offers, or 1 at 1
    static int lowerScale(int scale);
    // The next scale above [scale] that the setting offers, or MAX_SCALE at MAX_SCALE
    static int higherScale(int scale);
    // The lowest scale used for [userScale]: half of it rounded up, at least 1
    static int floorScale(int userScale);

    /**
     * Notes a frame's [workNs] against [budgetNs] and returns the scale for the next frames. In the GRACE_FRAMES after a step the frame only
     * counts for the stats.
     */
    int update(int64_t workNs, int64_t budgetNs);

    /**
     * Notes a frame's work time for the stats only, without changing the scale, for frames update() doesn't see.
     */
    void noteWork(int64_t workNs, int64_t budgetNs);

    /**
     * Back to [userScale] (clamped to 1 to MAX_SCALE) with an empty window, a new block and the starting hold, for a new user scale or
     * renderer. Keeps the stats.
     */
    void reset(int userScale);

    int getScale() const { return scale; }
    int getUserScale() const { return userScale; }
    int getFloorScale() const { return floor; }

    /**
     * Returns the stats since the last call and zeroes them.
     */
    Stats takeStats();

private:
    void clearWindow();
    void endBlock();
    void stepDown();
    void stepUp();

    static_assert(WINDOW_FRAMES <= 64, "the window is one bit per frame in a uint64_t");

    int userScale = 1;
    int floor = 1;
    int scale = 1;
    // One bit per frame of the window, set for an over frame, the next one written at windowPosition; windowOverFrames counts the set bits
    uint64_t window = 0;
    int windowPosition = 0;
    int windowOverFrames = 0;
    // The frames counted in the current block and the over frames among them
    int blockFrames = 0;
    int blockOverFrames = 0;
    // Quiet blocks in a row since the last block that wasn't quiet, step or reset
    int quietBlocks = 0;
    int holdBlocks = START_HOLD_BLOCKS;
    // The frames left in the last step up's probe and the over frames seen in it
    int probeFramesLeft = 0;
    int probeOverFrames = 0;
    // The blocks the last step up still has to last for its hold, after which the hold goes back to START_HOLD_BLOCKS; 0 when none is pending
    int holdCheckBlocksLeft = 0;
    // The frames left in the last step's grace
    int graceFramesLeft = 0;
    Stats stats;
};

#endif //DYNAMICRESCONTROLLER_H
