#ifndef EMULATORCORE_H
#define EMULATORCORE_H

#include <chrono>
#include <cstdint>
#include <cstddef>
#include <list>
#include <optional>
#include <string>
#include <vector>
#include "types.h"
#include "RewindManager.h"
#include "retroachievements/ProgressHandler.h"
#include "retroachievements/RAAchievement.h"
#include "retroachievements/RALeaderboard.h"

struct Frame;

namespace MelonDSAndroid
{

class LuaEngine;

/** What the emulation loop and the audio output use from the running core, whichever system it emulates. */
class EmulatorCore
{
public:
    virtual ~EmulatorCore() = default;

    // Emulator thread
    virtual void start() = 0;
    /** Runs one frame for the vsync at [presentDueTimeNs], or ASAP if 0; returns the scanlines it ran. */
    virtual melonDS::u32 runFrame(int64_t presentDueTimeNs) = 0;
    virtual void stop() = 0;

    // Any thread, while the emulator thread is parked
    virtual void reset() = 0;

    // Any thread
    virtual void pressKey(melonDS::u32 key) = 0;
    virtual void releaseKey(melonDS::u32 key) = 0;

    // Audio output: read and skew from the output callback only, trim and fill from any thread
    virtual int readAudioOutput(melonDS::s16* buffer, int length) = 0;
    virtual void setAudioOutputSkew(double skew) = 0;
    virtual int trimAudioOutput(int thresholdFrames, int keepFrames) = 0;
    virtual int getAudioOutputBufferFill() = 0;

    // While the emulator thread is parked, under presentationMutex
    /** The most bytes serializeState() writes, so the buffer for it. */
    virtual size_t getMaxStateSize() const = 0;
    /** The limit on a state file read, which leaves room for sections this version skips. */
    virtual size_t getMaxStateFileSize() const { return getMaxStateSize(); }
    /** Writes the state as a slot file holds it into [buffer]; returns its length, or 0 if it failed or did not fit. */
    virtual size_t serializeState(melonDS::u8* buffer, size_t size) = 0;
    /** Loads a state a slot file holds; false leaves the game as it was. */
    virtual bool deserializeState(const melonDS::u8* data, size_t size) = 0;
    virtual melonDS::RewindWindow getRewindWindow() = 0;
    // While the emulator thread is parked, without presentationMutex
    virtual bool loadRewindState(melonDS::RewindSaveState rewindSaveState) = 0;

    // Emulator thread, between frames
    /** Copies the last rewind capture's screenshot into its state, waiting for the GPU if [wait]. */
    virtual void finishRewindScreenshot(bool wait) = 0;
    /** Hands a save that only more frames would settle to the save writer, for a thread that parks; the DS core never holds one back. */
    virtual void writePendingGameSave() {}
    /** Writes what the game saved until now to its files, one held back included; false when that failed, and the save writer tries again. */
    virtual bool writeSaves() = 0;
    /** Whether the game may be in the middle of a save (SaveManager::IsChanging). */
    virtual bool isSaving() = 0;
    // Any thread
    /** Whether a multiplayer session or online play is on, which fast forward, a rewind or a state load would break. */
    virtual bool isPlayingWithOthers() const { return false; }
    /** While the game is paused its saves go to their files as soon as they are whole, as the system can end the app at any moment. */
    virtual void setSavesHurriedByPause(bool hurried) = 0;
    // Any thread but the emulator thread
    /** Waits for the next frame's screenshot in the screenshot buffer and gives its size in pixels; false if the core stopped. */
    virtual bool takeScreenshot(int& width, int& height) = 0;

    // Render thread, under presentationMutex
    /** The newest frame due at [vsyncTimeNs] or the last one again, waiting until [deadline] only if none is queued. */
    virtual Frame* getPresentationFrame(std::optional<std::chrono::time_point<std::chrono::steady_clock>> deadline, int64_t vsyncTimeNs, int64_t dueToleranceNs, int64_t upcomingFrameDueNs) = 0;
    // Any thread, before the core is destroyed
    virtual void abortPresentationWait() = 0;
    /** The sequence of the newest frame pushed for presentation, 0 for none; any thread, under presentationMutex. */
    virtual uint64_t getNewestFrameSequence() = 0;

    // RetroAchievements; any thread, under presentationMutex
    virtual void setupAchievements(
        std::list<RetroAchievements::RAAchievement> achievements,
        std::list<RetroAchievements::RALeaderboard> leaderboards,
        std::optional<std::string> richPresenceScript
    ) = 0;
    virtual void unloadRetroAchievementsData() = 0;
    virtual std::string getRichPresenceStatus() = 0;
    virtual std::vector<RetroAchievements::RARuntimeAchievement> getRuntimeAchievements() = 0;
    // Achievement progress source for savestates, null for the manager's own; emulator thread or before start.
    virtual void setAchievementsProgressHandler(RetroAchievements::ProgressHandler* handler) = 0;

    // Any thread; the engine says which of its calls each thread may make
    /** The engine that runs the game's Lua scripts, alive as long as the core. */
    virtual LuaEngine& getLuaEngine() = 0;

    // Constant for the core's life; any thread
    /** Frames a second the loop runs at without fast-forward. */
    virtual int getTargetFps() const = 0;
    /** Scanlines in one frame, the unit of runFrame()'s result. */
    virtual int getLinesPerFrame() const = 0;
    /** How long before the pacer's grid point a paced frame starts, on time to a fraction of a ms. */
    virtual int64_t getFrameStartLeadNs() const = 0;
    /** Frames a second of the real console. */
    virtual double getNativeFrameRate() const = 0;

    // Any thread
    /** Whether something the game saved isn't in its file yet. */
    virtual bool areSavesPending() const = 0;
    /** The file of a save whose last write failed, empty when there is none. */
    virtual std::string getFailedSavePath() const = 0;
    /** No save goes to its file while held (SaveManager::SetHeld). */
    virtual void setSavesHeld(bool held) = 0;
    /** A save goes to its file sooner, until setSavesHeld(false) (SaveManager::SetHurried). */
    virtual void hurrySaves() = 0;

protected:
    /** loadRewindState() of either core: the state through deserializeState(), then its [frame] counter and [rewindManager]'s window go back to it. */
    bool restoreRewindState(melonDS::RewindSaveState rewindSaveState, melonDS::RewindManager& rewindManager, int& frame)
    {
        if (!deserializeState(rewindSaveState.buffer, rewindSaveState.bufferContentSize))
            return false;

        frame = rewindSaveState.frame;
        rewindManager.OnRewindFromState(rewindSaveState);
        return true;
    }
};

}

#endif //EMULATORCORE_H
