/*
    Copyright 2016-2025 Arisotura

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

#ifndef REWINDMANAGER_H
#define REWINDMANAGER_H

#include <atomic>
#include <list>
#include <mutex>
#include <optional>
#include "types.h"

namespace melonDS
{

struct RewindSaveState {
    u8* buffer;
    u32 bufferSize;
    u32 bufferContentSize;
    u8* screenshot;
    u32 screenshotSize;
    int frame;
};

typedef struct {
    int currentFrame;
    std::list<melonDS::RewindSaveState> rewindStates;
    // The size in pixels of every state's screenshot
    int screenshotWidth;
    int screenshotHeight;
} RewindWindow;

class RewindManager
{
public:
    struct Settings
    {
        bool enabled;
        int lengthSeconds;
        int captureSpacingSeconds;
    };

    RewindManager(bool enabled, int rewindLengthSeconds, int rewindCapturingIntervalSeconds, size_t rewindBufferSize, size_t screenshotBufferSize);
    ~RewindManager();
    /** Any thread: the emulator thread takes them with ApplyPendingSettings() before its next frame, since a change can free the states in use; the latest wins. */
    void RequestSettings(bool enabled, int lengthSeconds, int captureSpacingSeconds);
    /** Whether RequestSettings() left settings that ApplyPendingSettings() has not taken yet; emulator thread, before a frame. */
    bool HasPendingSettings() const { return HasPendingSettingsFlag.load(std::memory_order_acquire); }
    /** Emulator thread, before a frame: applies the latest settings from RequestSettings(), if any. */
    void ApplyPendingSettings();
    bool ShouldCaptureState(int currentFrame);
    // Null when the window is empty and there's no memory for a first state
    RewindSaveState* GetNextRewindSaveState(int currentFrame);
    /** Emulator thread, per frame: allocates the next capture ahead and writes its buffer a slice per frame. */
    void PrepareNextRewindSaveState();
    // The window's state for [frame], or null
    RewindSaveState* FindRewindSaveState(int frame);
    std::list<RewindSaveState> GetRewindWindow();
    void OnRewindFromState(RewindSaveState state);
    void Reset();

private:
    void UpdateRewindSettings(bool enabled, int rewindLengthSeconds, int rewindCapturingIntervalSeconds);
    // With a null buffer when there's no memory for it; the window then stays at the size it has
    RewindSaveState CreateRewindSaveState(int frame);
    bool IsWindowFull() { return IsOutOfMemory || (int) RewindWindow.size() >= RewindWindowSize(); }
    void TrimRewindWindowIfRequired();
    void DeleteRewindSaveState(RewindSaveState state);
    int RewindWindowSize() { return RewindLengthSeconds / RewindCapturingIntervalSeconds; };

private:
    bool Enabled;
    // A state could not be allocated since the settings changed or states were last freed
    bool IsOutOfMemory = false;
    std::list<RewindSaveState> RewindWindow = std::list<RewindSaveState>();
    // The state that PrepareNextRewindSaveState() gets ready (its buffer is null when there's none), and how much of its buffer is written
    RewindSaveState SpareState = {};
    u32 SpareStatePreparedSize = 0;
    // The biggest state saved so far (0 before the first), which bounds how much of the next one's buffer is prepared
    u32 LargestSavestateSize = 0;
    int RewindLengthSeconds;
    int RewindCapturingIntervalSeconds;
    u32 SavestateBufferSize;
    u32 ScreenshotBufferSize;
    // Settings from RequestSettings() for the emulator thread's next frame, under PendingSettingsLock
    std::mutex PendingSettingsLock;
    std::optional<Settings> PendingSettings;
    std::atomic_bool HasPendingSettingsFlag = false;
};

}

#endif // REWINDMANAGER_H
