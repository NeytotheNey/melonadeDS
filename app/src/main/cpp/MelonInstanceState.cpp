#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include "MelonInstance.h"
#include "MelonInstanceInternal.h"
#include "Platform.h"

using namespace std;
using namespace melonDS;
using namespace melonDS::Platform;

namespace MelonDSAndroid
{

void MelonInstance::applyRewindSettings()
{
    // Turning rewind off or shortening the window frees states, so the last capture's screenshot is put in its state first
    finishRewindScreenshot(true);
    rewindManager.ApplyPendingSettings();
}

void MelonInstance::finishRewindScreenshot(bool wait)
{
    // If the save failed no state waits for it and the screenshot is dropped; resets and rewinds cannot interleave.
    RewindSaveState* state = rewindManager.FindRewindSaveState(pendingRewindScreenshotFrame);
    // With the OpenGL thread this also waits for its jobs, which a pause needs before other threads use the console
    runGl(GLThread::Reason_Frontend, [&]()
    {
        if (screenshotRenderer->finishScreenshotReadback(state ? state->screenshot : nullptr, wait))
            pendingRewindScreenshotFrame = -1;
    });
}

void MelonInstance::requestNdsSaveWrite(const u8* saveData, u32 saveLength, u32 writeOffset, u32 writeLength)
{
    if (ndsSave)
        ndsSave->RequestFlush(saveData, saveLength, writeOffset, writeLength);
}

void MelonInstance::requestGbaSaveWrite(const u8* saveData, u32 saveLength, u32 writeOffset, u32 writeLength)
{
    if (gbaSave)
        gbaSave->RequestFlush(saveData, saveLength, writeOffset, writeLength);
}

void MelonInstance::syncNdsSaveFromState(const u8* saveData, u32 saveLength)
{
    if (ndsSave)
        ndsSave->SyncFromState(saveData, saveLength);
}

void MelonInstance::syncGbaSaveFromState(const u8* saveData, u32 saveLength)
{
    if (gbaSave)
        gbaSave->SyncFromState(saveData, saveLength);
}

void MelonInstance::requestFirmwareSaveWrite(const u8* saveData, u32 saveLength, u32 writeOffset, u32 writeLength)
{
    if (firmwareSave)
        firmwareSave->RequestFlush(saveData, saveLength, writeOffset, writeLength);
}

bool MelonInstance::areSavesPending() const
{
    for (SaveManager* save : {ndsSave.get(), gbaSave.get(), firmwareSave.get()})
    {
        if (save && save->IsPending())
            return true;
    }
    return false;
}

bool MelonInstance::isNdsSavePending() const
{
    return ndsSave && ndsSave->IsPending();
}

std::string MelonInstance::getFailedSavePath() const
{
    for (SaveManager* save : {ndsSave.get(), gbaSave.get(), firmwareSave.get()})
    {
        if (save && save->HasFailed())
            return save->GetPath();
    }
    return "";
}

bool MelonInstance::writeSaves()
{
    bool areWritten = true;
    for (SaveManager* save : {ndsSave.get(), gbaSave.get(), firmwareSave.get()})
    {
        if (save && !save->FlushSecondaryBuffer())
            areWritten = false;
    }
    return areWritten;
}

void MelonInstance::setSavesHeld(bool held)
{
    for (SaveManager* save : {ndsSave.get(), gbaSave.get(), firmwareSave.get()})
    {
        if (save)
            save->SetHeld(held);
    }
}

void MelonInstance::hurrySaves()
{
    for (SaveManager* save : {ndsSave.get(), gbaSave.get(), firmwareSave.get()})
    {
        if (save)
            save->SetHurried();
    }
}

bool MelonInstance::isSaving()
{
    // No frame runs anymore, so no save ends
    if (hasLostGlContext)
        return false;
    for (SaveManager* save : {ndsSave.get(), gbaSave.get(), firmwareSave.get()})
    {
        if (save && save->IsChanging())
            return true;
    }
    return false;
}

void MelonInstance::setSavesHurriedByPause(bool hurried)
{
    for (SaveManager* save : {ndsSave.get(), gbaSave.get(), firmwareSave.get()})
    {
        if (save && hurried)
            save->SetHurriedByPause();
        else if (save)
            save->SetHeld(false);
    }
}

bool MelonInstance::saveState(Savestate* state)
{
    if (!retroAchievementsManager->DoSavestate(state))
        return false;

    return nds->DoSavestate(state);
}

bool MelonInstance::loadState(Savestate* state)
{
    if (!loadStateWithBackup(state))
        return false;

    // Loads happen on other threads, so the scripts hear about it before the next frame
    luaEngine.notifyStateLoaded();
    return true;
}

size_t MelonInstance::serializeState(u8* buffer, size_t size)
{
    // The same bytes as a growing buffer gives, as long as the state fits
    Savestate state(buffer, (u32) std::min<size_t>(size, UINT32_MAX), true);
    if (state.Error || !saveState(&state) || state.Error)
        return 0;

    return state.Length();
}

bool MelonInstance::deserializeState(const u8* data, size_t size)
{
    if (isPlayingWithOthers())
    {
        Platform::Log(Platform::LogLevel::Warn, "A state isn't loaded during multiplayer or online play\n");
        return false;
    }
    if (size > UINT32_MAX)
        return false;

    // Reading never writes, so the const_cast is safe
    Savestate state(const_cast<u8*>(data), (u32) size, false);
    return loadState(&state);
}

bool MelonInstance::restoreState(Savestate* state)
{
    if (!retroAchievementsManager->DoSavestate(state))
        return false;

    if (!nds->DoSavestate(state))
        return false;

    gameState.reset();
    setBatteryLevels();
    setDateTime();
    return true;
}

bool MelonInstance::loadStateWithBackup(Savestate* state)
{
    // A bad header (wrong magic, version or length, as in a truncated file) is found when the state is opened, before anything is loaded
    if (state->Error)
        return false;

    std::unique_ptr<Savestate> backup = std::make_unique<Savestate>(Savestate::DEFAULT_SIZE);
    if (backup->Error)
    {
        Platform::Log(Platform::LogLevel::Error, "Failed to allocate memory for state backup\n");
        return false;
    }

    if (!saveState(backup.get()) || backup->Error)
    {
        Platform::Log(Platform::LogLevel::Error, "Failed to back up state, aborting load\n");
        return false;
    }

    // The core doesn't stop at the first error, so a load that fails partway leaves the emulator half-loaded
    if (!restoreState(state) || state->Error)
    {
        // The backup was saved (and finished), so it's read back through a state that loads from its buffer
        Savestate backupState(backup->Buffer(), backup->Length(), false);
        if (backupState.Error || !restoreState(&backupState) || backupState.Error)
            Platform::Log(Platform::LogLevel::Error, "Failed to load backup state\n");
        else
            Platform::Log(Platform::LogLevel::Info, "Backup state loaded\n");

        return false;
    }

    return true;
}

RewindWindow MelonInstance::getRewindWindow()
{
    return RewindWindow {
        .currentFrame = frame,
        .rewindStates = rewindManager.GetRewindWindow(),
        .screenshotWidth = REWIND_SCREENSHOT_WIDTH,
        .screenshotHeight = REWIND_SCREENSHOT_HEIGHT,
    };
}

bool MelonInstance::loadRewindState(RewindSaveState rewindSaveState)
{
    return restoreRewindState(rewindSaveState, rewindManager, frame);
}

void MelonInstance::saveRewindState(RewindSaveState* rewindSaveState)
{
    Savestate* savestate = new Savestate(rewindSaveState->buffer, rewindSaveState->bufferSize, true);
    // The core reports success for a state that didn't fit its buffer, with Error set and no length written
    if (saveState(savestate) && !savestate->Error)
    {
        rewindSaveState->bufferContentSize = savestate->Length();
        // The GL renderers' screenshot is still on its way (see finishRewindScreenshot())
        if (screenshotRenderer->isScreenshotReadbackPending())
            pendingRewindScreenshotFrame = rewindSaveState->frame;
        else
            memcpy(rewindSaveState->screenshot, screenshotRenderer->getScreenshot(), rewindSaveState->screenshotSize);
    }
    else
    {
        // 0, as GbaCore::captureRewindState() does, so a load refuses the entry rather than reading a partial state or the buffer's
        // older contents
        rewindSaveState->bufferContentSize = 0;
    }

    delete savestate;
}

}
