package me.magnum.melonds.ui.emulator

import android.net.Uri
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import me.magnum.melonds.common.runtime.ScreenshotFrameBufferProvider
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.repositories.SaveStatesRepository
import me.magnum.melonds.domain.services.EmulatorManager
import me.magnum.melonds.domain.services.MultiplayerManager
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.emulator.EmulatorSession
import me.magnum.melonds.ui.emulator.model.EmulatorState
import me.magnum.melonds.ui.emulator.model.RAEventUi
import me.magnum.melonds.ui.emulator.model.ToastEvent

/** The save state slots, quick save and quick load of the running game. */
class SaveStateActions(
    private val emulatorState: StateFlow<EmulatorState>,
    private val emulatorManager: EmulatorManager,
    private val emulatorSession: EmulatorSession,
    private val multiplayerManager: MultiplayerManager,
    private val saveStatesRepository: SaveStatesRepository,
    private val screenshotFrameBufferProvider: ScreenshotFrameBufferProvider,
    private val toastEvent: MutableSharedFlow<ToastEvent>,
    private val achievementsEvent: MutableSharedFlow<RAEventUi>,
    private val sessionCoroutineScope: CoroutineScope,
) {

    private val _stateSavedEvent = MutableSharedFlow<Unit>(extraBufferCapacity = 1)
    /** Each successful save, to a slot or a quick save. */
    val stateSavedEvent = _stateSavedEvent.asSharedFlow()

    // Main thread only: counts pauseEmulator() and onOpenRewind() calls, so a save or load sees another owner paused the game meanwhile
    private var pauseRequestCount = 0
    // Held for a whole save or load (pause to screenshot), a delete and a listing, so these run in the order they were asked
    private val saveStateMutex = Mutex()

    /** Another owner asked for a pause; call on the main thread. */
    fun onPauseRequested() {
        pauseRequestCount++
    }

    /** The running game's save state slots for the pause menu, listed off the main thread; none for the firmware or an unreadable folder. */
    suspend fun loadSaveStateSlots(): List<SaveStateSlot> {
        val rom = (emulatorState.value as? EmulatorState.RunningRom)?.rom ?: return emptyList()
        return saveStateMutex.withLock { getRomSaveStateSlotsOrEmpty(rom) }
    }

    // The pause menu closes without resuming when a slot is picked, so these resume the game on every outcome, unless something else paused it meanwhile
    fun saveStateToSlot(slot: SaveStateSlot) {
        sessionCoroutineScope.launch {
            val rom = (emulatorState.value as? EmulatorState.RunningRom)?.rom
            if (rom == null) {
                emulatorManager.resumeEmulator()
            } else if (!saveRomStateAndResume(rom) { slot }) {
                toastEvent.emit(ToastEvent.StateSaveFailed)
            }
        }
    }

    fun loadStateFromSlot(slot: SaveStateSlot) {
        sessionCoroutineScope.launch {
            val rom = (emulatorState.value as? EmulatorState.RunningRom)?.rom
            if (!slot.exists) {
                toastEvent.emit(ToastEvent.StateStateDoesNotExist)
                emulatorManager.resumeEmulator()
            } else if (multiplayerManager.isPlayingWithOthers()) {
                toastEvent.emit(ToastEvent.NotAvailableWhilePlayingWithOthers)
                emulatorManager.resumeEmulator()
            } else if (rom == null) {
                emulatorManager.resumeEmulator()
            } else if (!loadRomStateAndResume(rom) { slot }.first) {
                toastEvent.emit(ToastEvent.StateLoadFailed)
            }
        }
    }

    fun doQuickSave() {
        val currentState = emulatorState.value
        when (currentState) {
            is EmulatorState.RunningRom -> {
                sessionCoroutineScope.launch {
                    val isSaved = saveRomStateAndResume(currentState.rom) { saveStatesRepository.getRomQuickSaveStateSlot(currentState.rom) }
                    if (isSaved) {
                        toastEvent.emit(ToastEvent.QuickSaveSuccessful)
                    } else {
                        toastEvent.emit(ToastEvent.StateSaveFailed)
                    }
                }
            }
            is EmulatorState.RunningFirmware -> {
                toastEvent.tryEmit(ToastEvent.CannotSaveStateWhenRunningFirmware)
            }
            else -> {
                // Do nothing
            }
        }
    }

    fun doQuickLoad() {
        val currentState = emulatorState.value
        when (currentState) {
            is EmulatorState.RunningRom -> {
                if (emulatorSession.areSaveStateLoadsAllowed()) {
                    sessionCoroutineScope.launch {
                        if (multiplayerManager.isPlayingWithOthers()) {
                            toastEvent.emit(ToastEvent.NotAvailableWhilePlayingWithOthers)
                            return@launch
                        }
                        val (isLoaded, quickSlot) = loadRomStateAndResume(currentState.rom) {
                            saveStatesRepository.getRomQuickSaveStateSlot(currentState.rom)
                        }
                        if (isLoaded) {
                            toastEvent.emit(ToastEvent.QuickLoadSuccessful)
                        } else if (quickSlot.exists) {
                            toastEvent.emit(ToastEvent.StateLoadFailed)
                        }
                    }
                } else {
                    toastEvent.tryEmit(ToastEvent.CannotUseSaveStatesWhenRAHardcoreIsEnabled)
                }
            }
            is EmulatorState.RunningFirmware -> {
                toastEvent.tryEmit(ToastEvent.CannotLoadStateWhenRunningFirmware)
            }
            else -> {
                // Do nothing
            }
        }
    }

    /** Deletes the slot's save state and screenshot off the main thread; returns the slots after it (empty if they couldn't be listed), or null when the delete failed. */
    suspend fun deleteSaveStateSlot(slot: SaveStateSlot): List<SaveStateSlot>? {
        val rom = (emulatorState.value as? EmulatorState.RunningRom)?.rom ?: return null
        return saveStateMutex.withLock {
            try {
                saveStatesRepository.deleteRomSaveState(rom, slot)
            } catch (e: Exception) {
                DebugLog.warn(DebugLog.TAG, "Could not delete save state slot ${slot.slot}", e)
                return@withLock null
            }
            getRomSaveStateSlotsOrEmpty(rom)
        }
    }

    /** Pauses the game, saves the slot's state, resumes, then stores the next frame as its screenshot, all under [saveStateMutex]. */
    private suspend fun saveRomStateAndResume(rom: Rom, getSlot: suspend () -> SaveStateSlot): Boolean {
        // Read before the wait for the mutex, so a pause asked during that wait also counts
        val pauseRequestCountAtStart = pauseRequestCount
        return saveStateMutex.withLock {
            emulatorManager.pauseEmulator()
            val slot = getSlot()
            val isSaved = saveRomState(rom, slot)
            resumeUnlessPausedMeanwhile(pauseRequestCountAtStart)
            if (isSaved) {
                _stateSavedEvent.tryEmit(Unit)
                saveRomStateScreenshot(rom, slot)
            }
            isSaved
        }
    }

    /** Pauses the game, loads the slot's state and resumes, all under [saveStateMutex]; returns whether it loaded, and the slot. */
    private suspend fun loadRomStateAndResume(rom: Rom, getSlot: suspend () -> SaveStateSlot): Pair<Boolean, SaveStateSlot> {
        val pauseRequestCountAtStart = pauseRequestCount
        return saveStateMutex.withLock {
            emulatorManager.pauseEmulator()
            val slot = getSlot()
            val isLoaded = loadRomState(rom, slot)
            resumeUnlessPausedMeanwhile(pauseRequestCountAtStart)
            isLoaded to slot
        }
    }

    // On the main thread like every pause request, so either this resume is queued before that pause or it sees the count and leaves the pause to its owner
    private suspend fun resumeUnlessPausedMeanwhile(pauseRequestCountAtStart: Int) {
        if (pauseRequestCount == pauseRequestCountAtStart) {
            emulatorManager.resumeEmulator()
        }
    }

    /** Call with [saveStateMutex] held. */
    private suspend fun saveRomState(rom: Rom, slot: SaveStateSlot): Boolean {
        val slotUri = getRomSaveStateUriOrNull(rom, slot) ?: return false
        return emulatorManager.saveState(slotUri)
    }

    /** Call with [saveStateMutex] held, after the resume: the capture waits for the emulator's next frame. */
    private suspend fun saveRomStateScreenshot(rom: Rom, slot: SaveStateSlot) {
        saveStatesRepository.deleteRomSaveStateScreenshot(rom, slot)
        if (emulatorManager.takeScreenshot()) {
            val screenshot = withContext(Dispatchers.IO) { screenshotFrameBufferProvider.getScreenshot() }
            saveStatesRepository.setRomSaveStateScreenshot(rom, slot, screenshot)
        }
    }

    /** Call with [saveStateMutex] held. */
    private suspend fun loadRomState(rom: Rom, slot: SaveStateSlot): Boolean {
        if (!slot.exists) {
            return false
        }

        val slotUri = getRomSaveStateUriOrNull(rom, slot) ?: return false
        val success = emulatorManager.loadState(slotUri)
        if (success) {
            achievementsEvent.emit(RAEventUi.Reset)
        }

        return success
    }

    /** The slot's file, or null when it cannot be reached or made, so a failed save or load toasts instead of crashing. */
    private suspend fun getRomSaveStateUriOrNull(rom: Rom, slot: SaveStateSlot): Uri? {
        return try {
            saveStatesRepository.getRomSaveStateUri(rom, slot)
        } catch (e: Exception) {
            DebugLog.warn(DebugLog.TAG, "Could not get the file of save state slot ${slot.slot}", e)
            null
        }
    }

    /** The game's save state slots, or none when its save state folder can't be read, so the menu keeps its empty slots instead of crashing. */
    private suspend fun getRomSaveStateSlotsOrEmpty(rom: Rom): List<SaveStateSlot> {
        return try {
            saveStatesRepository.getRomSaveStates(rom)
        } catch (e: Exception) {
            DebugLog.warn(DebugLog.TAG, "Could not list the save state slots", e)
            emptyList()
        }
    }
}
