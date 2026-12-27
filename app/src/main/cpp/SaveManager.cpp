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

#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <chrono>

#include "SaveManager.h"
#include "Platform.h"
#include "PlatformAndroid.h"

// Larger than any cart's save memory.
static constexpr u64 MAX_SAVE_BYTES = 0x40000000;
// Retry backoff after a failed flush, in ticks of RETRY_TICK: 1, 2, 4, ... up to the cap.
static const u32 MAX_RETRY_DELAY_TICKS = 32;
static constexpr std::chrono::milliseconds RETRY_TICK(100);
// How long a hurried save waits for more of it: the shortest wait of a normal one, so it is no likelier to be a half one.
static constexpr std::chrono::seconds HURRIED_WAIT(1);
// A save with no change for this long is a whole one: the longest pause seen within a game's save is 36 ms, and mGBA waits 15 frames, the same time.
static constexpr std::chrono::milliseconds SETTLED_WAIT(250);
static const u32 SETTLED_FRAMES = 15;
// MAX_SAVE_FRAMES in real time, which keeps such a game from writing its file more often in fast forward.
static constexpr std::chrono::seconds MIN_OVERDUE_WAIT(8);
// A flush that keeps failing is logged on the first attempt and then every this many attempts.
static const u32 FLUSH_FAILURE_LOG_INTERVAL = 10;

bool SaveManager::Read(const std::string& path, std::unique_ptr<u8[]>& savedata, u32& savelen)
{
    Platform::FileHandle* file = Platform::OpenFile(path, Platform::FileMode::Read);
    if (!file)
        return false;

    // also what a file without a length gives
    u64 length = Platform::FileLength(file);
    bool isRead = length <= MAX_SAVE_BYTES;
    savelen = isRead ? (u32) length : 0;
    savedata = savelen ? std::make_unique<u8[]>(savelen) : nullptr;
    if (savelen)
    {
        Platform::FileRewind(file);
        isRead = Platform::FileRead(savedata.get(), savelen, 1, file) == 1;
    }
    Platform::CloseFile(file);
    if (!isRead)
        Log(LogLevel::Error, "SaveManager: %s can't be read\n", path.c_str());
    return isRead;
}

SaveManager::SaveManager(std::string path)
{
    SecondaryBuffer = nullptr;
    SecondaryBufferLength = 0;
    SecondaryBufferLock = Platform::Mutex_Create();

    FlushLock = Platform::Mutex_Create();
    WriteBuffer = nullptr;
    WriteBufferLength = 0;

    Thread = nullptr;
    Running = false;

    Path = path;

    Buffer = nullptr;
    Length = 0;
    FlushRequested = false;
    QuietFrames = SETTLED_FRAMES;

    FlushVersion = 0;
    PreviousFlushVersion = 0;
    TimeAtLastFlushRequest = 0;

    if (!path.empty())
    {
        Running = true;
        Thread = Platform::Thread_Create(std::bind(&SaveManager::run, this));
    }
}

SaveManager::~SaveManager()
{
    if (Running)
    {
        {
            // Under WakeLock, so the writer thread cannot miss it between its check and its wait
            std::lock_guard<std::mutex> lock(WakeLock);
            Running = false;
        }
        WakeCondition.notify_one();
        Platform::Thread_Wait(Thread);
        if (!FlushSecondaryBuffer())
            Log(LogLevel::Error, "SaveManager: Final flush to %s failed, save data was not written\n", Path.c_str());
    }

    SecondaryBuffer = nullptr;
    WriteBuffer = nullptr;

    Platform::Mutex_Free(FlushLock);
    Platform::Mutex_Free(SecondaryBufferLock);
    if (Thread)
        Platform::Thread_Free(Thread);

    Buffer = nullptr;
}

void SaveManager::RequestFlush(const u8* savedata, u32 savelen, u32 writeoffset, u32 writelen)
{
    if (Length != savelen)
    {
        Length = savelen;
        Buffer = std::make_unique<u8[]>(Length);

        memcpy(Buffer.get(), savedata, Length);
    }
    else
    {
        if ((writeoffset+writelen) > savelen)
        {
            u32 len = savelen - writeoffset;
            memcpy(&Buffer[writeoffset], &savedata[writeoffset], len);
            len = writelen - len;
            if (len > savelen) len = savelen;
            memcpy(&Buffer[0], &savedata[0], len);
        }
        else
        {
            memcpy(&Buffer[writeoffset], &savedata[writeoffset], writelen);
        }
    }

    FlushRequested = true;
}

void SaveManager::CheckFlush()
{
    CountFrame(FlushRequested);
    if (!FlushRequested) return;

    Platform::Mutex_Lock(SecondaryBufferLock);

    Log(LogLevel::Info, "SaveManager: Flush requested\n");

    if (SecondaryBufferLength != Length)
    {
        SecondaryBufferLength = Length;
        SecondaryBuffer = std::make_unique<u8[]>(SecondaryBufferLength);
    }

    memcpy(SecondaryBuffer.get(), Buffer.get(), Length);

    FlushRequested = false;
    TimeAtLastFlushRequest = time(nullptr);
    LastFlushRequest = std::chrono::steady_clock::now();
    if (FlushVersion == PreviousFlushVersion)
        RestartPendingTime();
    FlushVersion++;

    Platform::Mutex_Unlock(SecondaryBufferLock);

    WakeWriter();
}

bool SaveManager::IsPending()
{
    Platform::Mutex_Lock(SecondaryBufferLock);
    bool pending = FlushVersion != PreviousFlushVersion;
    Platform::Mutex_Unlock(SecondaryBufferLock);
    return pending;
}

void SaveManager::SetHeld(bool held)
{
    {
        std::lock_guard<std::mutex> lock(WakeLock);
        if (IsHeld && !held)
        {
            Platform::Mutex_Lock(SecondaryBufferLock);
            if (TimeAtLastFlushRequest != 0)
                TimeAtLastFlushRequest = time(nullptr);
            LastFlushRequest = std::chrono::steady_clock::now();
            Platform::Mutex_Unlock(SecondaryBufferLock);
        }
        IsHeld = held;
        if (!held)
            IsHurried = false;
    }
    WakeCondition.notify_one();
}

void SaveManager::SetHurried()
{
    {
        std::lock_guard<std::mutex> lock(WakeLock);
        IsHurried = true;
        HurriedWait = HURRIED_WAIT;
    }
    WakeCondition.notify_one();
}

void SaveManager::SetHurriedByPause()
{
    {
        std::lock_guard<std::mutex> lock(WakeLock);
        IsHurried = true;
        HurriedWait = SETTLED_WAIT;
    }
    WakeCondition.notify_one();
}

void SaveManager::CountFrame(bool isChanged)
{
    if (isChanged)
    {
        if (QuietFrames >= SETTLED_FRAMES)
            ChangingFrames = 0;
        QuietFrames = 0;
    }
    else if (QuietFrames < SETTLED_FRAMES)
        QuietFrames++;

    if (ChangingFrames <= MAX_SAVE_FRAMES)
        ChangingFrames++;

    // Each change starts the two seconds over, so a game that never stops needs a limit; IsChanging() keeps a real save whole
    Platform::Mutex_Lock(SecondaryBufferLock);
    if (PendingFrames <= MAX_SAVE_FRAMES)
        PendingFrames++;
    bool wasOverdue = IsOverdue;
    IsOverdue = FlushVersion != PreviousFlushVersion && PendingFrames > MAX_SAVE_FRAMES && !IsChanging()
        && std::chrono::steady_clock::now() - PendingSince >= MIN_OVERDUE_WAIT;
    bool isNewlyOverdue = IsOverdue && !wasOverdue;
    Platform::Mutex_Unlock(SecondaryBufferLock);
    if (isNewlyOverdue)
        WakeWriter();
}

void SaveManager::WakeWriter()
{
    // The writer thread reads what it waits for with WakeLock held, so this notify can't fall between its read and its wait.
    {
        std::lock_guard<std::mutex> lock(WakeLock);
    }
    WakeCondition.notify_one();
}

void SaveManager::RestartPendingTime()
{
    PendingFrames = 0;
    PendingSince = std::chrono::steady_clock::now();
    IsOverdue = false;
}

bool SaveManager::IsChanging() const
{
    return QuietFrames < SETTLED_FRAMES && ChangingFrames <= MAX_SAVE_FRAMES;
}

void SaveManager::SyncFromState(const u8* savedata, u32 savelen)
{
    // Write a pending in-game save before the state replaces it; on failure it stays pending for retry.
    if (Running)
    {
        CheckFlush();

        // The game may still be partway through a multi-write save if its last write is under the 2 s debounce; it's written anyway
        Platform::Mutex_Lock(SecondaryBufferLock);
        bool pending = FlushVersion != PreviousFlushVersion;
        time_t timeAtLastFlushRequest = TimeAtLastFlushRequest;
        Platform::Mutex_Unlock(SecondaryBufferLock);
        if (pending && timeAtLastFlushRequest != 0 && difftime(time(nullptr), timeAtLastFlushRequest) < 2)
            Log(LogLevel::Warn, "SaveManager: Writing a save to %s that's under 2 s old before a state load, the game may still be saving\n", Path.c_str());

        if (!FlushSecondaryBuffer())
            Log(LogLevel::Error, "SaveManager: Failed to write the pending save to %s before a state load, will retry\n", Path.c_str());
    }

    // Take the whole image so the game's next partial write lands on the state's data.
    if (Length != savelen)
    {
        Length = savelen;
        Buffer = Length ? std::make_unique<u8[]>(Length) : nullptr;
    }
    if (Length)
        memcpy(Buffer.get(), savedata, Length);

    // No FlushRequested here, so nothing reaches the disk until the game saves
}

void SaveManager::run()
{
    u32 failedAttempts = 0;
    u32 retryDelayTicks = 0;

    std::unique_lock<std::mutex> wakeLock(WakeLock);
    for (;;)
    {
        if (!Running) return;

        // CheckFlush() (on the emulator thread) and FlushSecondaryBuffer() change it under the lock.
        Platform::Mutex_Lock(SecondaryBufferLock);
        time_t timeAtLastFlushRequest = TimeAtLastFlushRequest;
        auto hurriedTime = LastFlushRequest + HurriedWait;
        bool isOverdue = IsOverdue;
        Platform::Mutex_Unlock(SecondaryBufferLock);

        // Nothing pending, or held: sleep until CheckFlush(), SetHeld() or the destructor wakes the thread.
        if (timeAtLastFlushRequest == 0 || IsHeld)
        {
            WakeCondition.wait(wakeLock);
            continue;
        }

        // Two seconds after the last flush request, so the game's write has ended; a request during the wait moves the time and the next pass waits on.
        // Whole seconds are counted, so that is 1 to 2 s; a hurried save always takes HurriedWait.
        // An overdue one doesn't wait for more.
        if (!isOverdue && IsHurried && std::chrono::steady_clock::now() < hurriedTime)
        {
            WakeCondition.wait_until(wakeLock, hurriedTime);
            continue;
        }
        if (!isOverdue && !IsHurried && difftime(time(nullptr), timeAtLastFlushRequest) < 2)
        {
            WakeCondition.wait_until(wakeLock, std::chrono::system_clock::from_time_t(timeAtLastFlushRequest + 2));
            continue;
        }

        // No file I/O with WakeLock held, so CheckFlush() never waits for a write.
        wakeLock.unlock();
        bool flushed = FlushSecondaryBuffer();
        wakeLock.lock();

        if (flushed)
        {
            if (failedAttempts > 0)
                Log(LogLevel::Info, "SaveManager: Flush to %s succeeded after %u failed attempts\n", Path.c_str(), failedAttempts);

            failedAttempts = 0;
            retryDelayTicks = 0;
        }
        else
        {
            // The data is still pending, so it gets retried once the backoff runs out.
            failedAttempts++;
            retryDelayTicks = retryDelayTicks ? std::min(retryDelayTicks * 2, MAX_RETRY_DELAY_TICKS) : 1;

            if (failedAttempts == 1 || (failedAttempts % FLUSH_FAILURE_LOG_INTERVAL) == 0)
                Log(LogLevel::Error, "SaveManager: Failed to write save to %s (%u attempts), will retry\n", Path.c_str(), failedAttempts);

            // A new request doesn't cut the backoff short; only the destructor does, so shutdown isn't delayed by it.
            WakeCondition.wait_for(wakeLock, RETRY_TICK * retryDelayTicks, [this] { return !Running; });
        }
    }
}

bool SaveManager::FlushSecondaryBuffer()
{
    Platform::Mutex_Lock(FlushLock);
    // Hold SecondaryBufferLock only to snapshot, or the emulator thread stalls in CheckFlush().
    Platform::Mutex_Lock(SecondaryBufferLock);

    // There's no point in re-writing the exact same data.
    if (!SecondaryBuffer || FlushVersion == PreviousFlushVersion)
    {
        // Nothing to write, so the writer thread goes back to sleep instead of trying again at once
        TimeAtLastFlushRequest = 0;
        Platform::Mutex_Unlock(SecondaryBufferLock);
        Platform::Mutex_Unlock(FlushLock);
        return true;
    }

    if (WriteBufferLength != SecondaryBufferLength)
    {
        WriteBufferLength = SecondaryBufferLength;
        WriteBuffer = std::make_unique<u8[]>(WriteBufferLength);
    }

    memcpy(WriteBuffer.get(), SecondaryBuffer.get(), WriteBufferLength);
    u32 version = FlushVersion;
    Platform::Mutex_Unlock(SecondaryBufferLock);

    bool flushed = Platform::WriteSaveFile(Path, WriteBuffer.get(), WriteBufferLength);
    if (flushed)
        Log(LogLevel::Info, "SaveManager: Wrote %u bytes to %s\n", WriteBufferLength, Path.c_str());

    // Mark only the written version flushed, so a request during the write or a failed write is retried.
    if (flushed)
    {
        Platform::Mutex_Lock(SecondaryBufferLock);
        PreviousFlushVersion = version;
        if (FlushVersion == version)
            TimeAtLastFlushRequest = 0;
        RestartPendingTime();
        Platform::Mutex_Unlock(SecondaryBufferLock);
    }
    Failed = !flushed;
    Platform::Mutex_Unlock(FlushLock);
    return flushed;
}
