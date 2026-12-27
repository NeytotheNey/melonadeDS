/*
    Copyright 2016-2022 melonDS team

    This file is part of melonDS.

    melonDS is free software: you can redistribute it and/or modify it under
    the terms of the GNU General Public License as published by the Free
    Software Foundation, either version 3 of the License, or (at your option)
    any later version.

    melonDS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with melonDS. If not, see http://www.gnu.org/licenses/.
*/

#ifndef SAVEMANAGER_H
#define SAVEMANAGER_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <unistd.h>
#include <time.h>

#include "types.h"
#include "Platform.h"

using namespace melonDS;
using namespace melonDS::Platform;

class SaveManager
{
public:
    // The save of a game that writes all the time waits for both, 60 s of game time and of real time, as some real saves take over 10 s.
    static constexpr u32 MAX_PENDING_FRAMES = 3600;
    static constexpr std::chrono::seconds MIN_PENDING_TIME {60};

    SaveManager(std::string path);
    ~SaveManager();

    // Reads the whole save at [path], null when it's empty; false when it can't be read, as the game would write over what looks like an empty save.
    static bool Read(const std::string& path, std::unique_ptr<u8[]>& savedata, u32& savelen);

    void RequestFlush(const u8* savedata, u32 savelen, u32 writeoffset, u32 writelen);
    // Emulator thread, after every DS frame; a GBA game's only when mGBA hands the save over.
    void CheckFlush();
    // Emulator thread, after every frame, for IsChanging() and the longest wait of a pending save; CheckFlush() does it for a DS game.
    void CountFrame(bool isChanged);

    // Takes the state's save image as the in-memory copy without writing it; a pending save is written first.
    void SyncFromState(const u8* savedata, u32 savelen);

    // Any thread: whether something the game saved isn't in the file yet.
    bool IsPending();
    // Any thread: whether the last try to write the file failed, so what the game saved is still pending.
    bool HasFailed() const { return Failed; }
    const std::string& GetPath() const { return Path; }
    // Any thread: while held, the writer thread starts no write; let go, its two seconds start over, for a game that stopped in the middle of a save.
    void SetHeld(bool held);
    // Any thread, before the computer sleeps: from now on a save is written a second after its last change, the least it ever waits, instead of up to two; SetHeld(false) ends it.
    void SetHurried();
    // Any thread, once the player pauses or leaves the app: the same with SETTLED_WAIT, as the system can end the app at any moment.
    void SetHurriedByPause();
    // Emulator thread: whether the game may be in the middle of a save, which ends with SETTLED_FRAMES without a change and takes MAX_SAVE_FRAMES at most.
    bool IsChanging() const;

    // Returns false if the data could not be flushed and is left pending for a retry, true if there was nothing to flush.
    bool FlushSecondaryBuffer();

private:

    void run();
    void WakeWriter();
    // Under SecondaryBufferLock: the first change that isn't in the file is made now.
    void RestartPendingTime();

    std::string Path;

    std::atomic_bool Running;
    std::atomic_bool Failed = false;
    // The writer thread sleeps on WakeCondition; CheckFlush() and the destructor take WakeLock before they notify it.
    std::mutex WakeLock;
    std::condition_variable WakeCondition;
    // under WakeLock
    bool IsHeld = false;
    bool IsHurried = false;
    std::chrono::milliseconds HurriedWait {};

    std::unique_ptr<u8[]> Buffer;
    u32 Length;
    bool FlushRequested;

    // Emulator thread: the frames since the last change, and since the first one that came after SETTLED_FRAMES without any; neither counts past its limit.
    u32 QuietFrames;
    u32 ChangingFrames = 0;

    Platform::Thread* Thread;
    Platform::Mutex* SecondaryBufferLock;
    std::unique_ptr<u8[]> SecondaryBuffer;
    u32 SecondaryBufferLength;

    // Serializes FlushSecondaryBuffer() calls, kept apart from SecondaryBufferLock so CheckFlush() never has to wait for file I/O.
    Platform::Mutex* FlushLock;
    // Snapshot of SecondaryBuffer written to the file outside of SecondaryBufferLock, only touched while holding FlushLock.
    std::unique_ptr<u8[]> WriteBuffer;
    u32 WriteBufferLength;

    time_t TimeAtLastFlushRequest;
    // the same moment, finer than a second
    std::chrono::steady_clock::time_point LastFlushRequest;

    // Under SecondaryBufferLock: how long something has been pending, in frames (not counted past the limit) and since when, and whether it's written without more waiting.
    u32 PendingFrames = 0;
    std::chrono::steady_clock::time_point PendingSince;
    bool IsOverdue = false;

    // Kept in case the app closes before a flush cycle is finished
    u32 PreviousFlushVersion;
    u32 FlushVersion;
};

#endif // SAVEMANAGER_H
