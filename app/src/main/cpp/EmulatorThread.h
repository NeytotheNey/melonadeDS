#ifndef EMULATORTHREAD_H
#define EMULATORTHREAD_H

#include <cstdint>

/** The app's emulator thread: emulate(), its frame pacing and the pause, resume and stop handshake with the JNI calls. */
namespace EmulatorThread
{
    /** Fast-forward speed and the frame pacing switches from the emulator configuration; any thread. */
    void setPacingSettings(float speedMultiplier, bool isVsyncPacingEnabled, bool isBufferEnabled);
    /** A new game starts unpaused. */
    void clearPause();
    /** Starts the thread at the running core's frame rate, without fast-forward. */
    void start();

    /** The render thread's vsync callback feeds the pacing. */
    void onDisplayVsync(int64_t vsyncTimeNs);
    int64_t getRefreshPeriodNs();
    /** Due vsync of the frame being emulated, or 0 if unpaced, so the render thread knows whether to wait. */
    int64_t getUpcomingFrameDueNs();

    /** Started, paused and parked between frames, read without the lock. */
    bool isParked();
    /** Started and paused, read without the lock. */
    bool isPaused();
    bool isFastForwarding();
    float getFps();

    /** With [finishSave] the thread, parked or not, runs on until a save the game is in the middle of is whole; the saves then go to their files at once. */
    void pause(bool finishSave);
    /** Also syncs the DS clock to the device when the thread is parked. */
    void resume();
    /** Pauses and waits for the thread to park, with [finishSave] as in pause(), else at once; false if not running, stopping, or resumed by another thread meanwhile. */
    bool pauseAndWait(bool& wasPaused, bool finishSave);
    /** Waits for the thread to park, its game's save finished, until a resume or a stop. */
    void waitForPark();
    /** Stops the thread if it runs, once the game has finished its save, and waits for it to end. */
    void stopAndJoin();

    void setFastForward(bool enabled);
    /** After a configuration change: fast-forward at [speedMultiplier], if it is on. */
    void reapplyFastForward(float speedMultiplier);
}

#endif //EMULATORTHREAD_H
