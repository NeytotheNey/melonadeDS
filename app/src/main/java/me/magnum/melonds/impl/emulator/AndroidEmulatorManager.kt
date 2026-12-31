package me.magnum.melonds.impl.emulator

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.asCoroutineDispatcher
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.merge
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.isActive
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import me.magnum.melonds.BuildConfig
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.common.PermissionHandler
import me.magnum.melonds.common.UriPermissionManager
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.common.runtime.ScreenshotFrameBufferProvider
import me.magnum.melonds.domain.model.Cheat
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.EmulatorConfiguration
import me.magnum.melonds.domain.model.MicSource
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.camera.GbaExpandArea
import me.magnum.melonds.domain.model.emulator.EmulatorEvent
import me.magnum.melonds.domain.model.emulator.FirmwareLaunchResult
import me.magnum.melonds.domain.model.emulator.LuaScriptStatus
import me.magnum.melonds.domain.model.emulator.RomLaunchInfo
import me.magnum.melonds.domain.model.emulator.RomLaunchResult
import me.magnum.melonds.domain.model.retroachievements.GameAchievementData
import me.magnum.melonds.domain.model.retroachievements.RAEvent
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomGbaSlotConfig
import me.magnum.melonds.domain.model.rom.config.RuntimeConsoleType
import me.magnum.melonds.domain.model.rom.config.RuntimeEnum
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.domain.services.EmulatorManager
import me.magnum.melonds.impl.lua.LuaScriptDataStore
import me.magnum.melonds.impl.lua.LuaScriptStorage
import me.magnum.melonds.impl.camera.DSiCameraSourceMultiplexer
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.DebugSwitches
import me.magnum.melonds.impl.diagnostics.LaunchStepLog
import me.magnum.melonds.domain.model.rewind.RewindSaveState
import me.magnum.melonds.domain.model.rewind.RewindWindow
import me.magnum.melonds.impl.cheats.GbaCheatCode
import java.util.concurrent.Executors

class AndroidEmulatorManager(
    private val context: Context,
    private val settingsRepository: SettingsRepository,
    private val sramProvider: SramProvider,
    private val saveBackupManager: SaveBackupManager,
    private val saveFileWriter: SaveFileWriter,
    private val screenshotFrameBufferProvider: ScreenshotFrameBufferProvider,
    private val romFileProcessorFactory: RomFileProcessorFactory,
    private val permissionHandler: PermissionHandler,
    private val uriPermissionManager: UriPermissionManager,
    private val cameraManager: DSiCameraSourceMultiplexer,
    private val luaScriptDataStore: LuaScriptDataStore,
    romsRepository: RomsRepository,
) : EmulatorManager {

    private companion object {
        // One thread for the process, as the native emulator is one; the calls that run here and why are in code-notes.md, "Emulator control thread"
        val controlDispatcher = Executors.newSingleThreadExecutor { Thread(it, "EmulatorControl") }.asCoroutineDispatcher()
    }

    private val _emulatorEvents = MutableSharedFlow<EmulatorEvent>(extraBufferCapacity = Int.MAX_VALUE)
    override val emulatorEvents: Flow<EmulatorEvent> = merge(_emulatorEvents, saveFileWriter.writeFailures.map { EmulatorEvent.SaveWriteFailed })

    private val achievementsSharedFlow = MutableSharedFlow<RAEvent>(replay = 0, extraBufferCapacity = Int.MAX_VALUE)

    private val luaScriptSession = LuaScriptSession(context, luaScriptDataStore, _emulatorEvents)

    private val playTimeTracker = PlayTimeTracker(addPlayTime = romsRepository::addRomPlayTime)

    // Held by a launch from the native setup to the start, and by stopEmulator(), so a stop never runs in the middle of a launch
    private val sessionLock = Any()

    // The running game's widescreen width and camera margin: the launch ones, then whatever setWideView() changed them to
    @Volatile
    private var romWideViewWidth = 0
    @Volatile
    private var romWideViewMargin = 0

    // The running game's save file, backed up at game start, with each state load and with each rewind of a GBA game; null for a firmware boot
    @Volatile
    private var currentSram: SramSession? = null

    /** The running game's save, and the mark that stops the ROM details screen restoring a backup over it. */
    private class SramSession(val location: SramLocation, val runningGame: SaveBackupManager.RunningGame, val isGba: Boolean)

    // Used on the message queue's thread only
    private val multiplayerWifiLocks = MultiplayerWifiLocks(context)

    private val messageQueue = EmulatorMessageQueue { type, data ->
        when (type) {
            EmulatorEventType.EventRAAchievementPrimed,
            EmulatorEventType.EventRAAchievementTriggered,
            EmulatorEventType.EventRAAchievementUnprimed,
            EmulatorEventType.EventRAAchievementProgressUpdated,
            EmulatorEventType.EventRALeaderboardAttemptStarted,
            EmulatorEventType.EventRALeaderboardAttemptUpdated,
            EmulatorEventType.EventRALeaderboardAttemptCanceled,
            EmulatorEventType.EventRALeaderboardAttemptCompleted -> {
                EmulatorEventDecoder.decodeAchievementEvent(type, data)?.let { achievementsSharedFlow.tryEmit(it) }
            }
            EmulatorEventType.EventLuaScriptStopped -> {
                val scriptId = data.getInt()
                val error = String(ByteArray(data.getInt()).apply { data.get(this) })
                luaScriptSession.onScriptStopped(scriptId, error)
            }
            EmulatorEventType.EventLuaDataSaved -> luaScriptSession.onDataSaved()
            EmulatorEventType.EventMultiplayerSessionChanged -> multiplayerWifiLocks.setHeld(data.getInt() != 0)
            else -> EmulatorEventDecoder.decodeEmulatorEvent(type, data)?.let { _emulatorEvents.tryEmit(it) }
        }
    }

    override suspend fun loadRom(
        rom: Rom,
        romLaunchInfo: Deferred<RomLaunchInfo>,
        luaScripts: Deferred<LuaScriptStorage.LaunchScripts>,
        areLuaStateLoadsAllowed: Boolean,
        wideViewWidth: Int,
        wideViewMargin: Int,
        gbaWideView: suspend () -> GbaExpandArea?,
    ): RomLaunchResult {
        romWideViewWidth = wideViewWidth
        romWideViewMargin = wideViewMargin
        return withContext(Dispatchers.IO) {
            LaunchStepLog.mark("loadRom IO block")
            val fileRomDocument = DocumentFile.fromSingleUri(context, rom.uri) ?: return@withContext RomLaunchResult.LaunchFailedRomNotFound
            val fileRomProcessor = romFileProcessorFactory.getFileRomProcessorForDocument(fileRomDocument)
            val romUri = fileRomProcessor?.getRealRomUri(rom) ?: return@withContext if (uriPermissionManager.isRomFolderAccessLost(rom)) {
                RomLaunchResult.LaunchFailedRomFolderAccessLost
            } else {
                RomLaunchResult.LaunchFailedRomNotSupported
            }
            LaunchStepLog.mark("ROM URI resolved")
            // A header that couldn't be read beside the load gets a second try
            val getLuaDataGameKey = { info: RomLaunchInfo ->
                LuaScriptDataStore.getGameKey(info.gameCode ?: fileRomProcessor.getRomInfo(rom)?.gameCode, rom.uri.toString())
            }
            if (rom.system == RomSystem.GBA) {
                return@withContext loadGbaRom(rom, romUri, romLaunchInfo, luaScripts, areLuaStateLoadsAllowed, gbaWideView, getLuaDataGameKey)
            }

            val configuration = getRomEmulatorConfiguration(rom)
            applyDebugSwitches()
            DebugLog.logConfiguration("rom launch", rom, configuration, null, settingsRepository)
            LaunchStepLog.mark("configuration read")
            // Held until the game starts or fails, so the session's end (stopEmulator) can't clean up the native instance halfway
            synchronized(sessionLock) {
                // A session that ended while the configuration was read sets nothing up
                ensureActive()
                setupEmulator(configuration)
                LaunchStepLog.mark("core set up")

                endSramSession()
                val sram = try {
                    sramProvider.getSramForRom(rom)
                } catch (exception: RomFolderUnreadableException) {
                    DebugLog.warn(DebugLog.TAG, "Not starting the game", exception)
                    return@withContext RomLaunchResult.LaunchFailedRomFolderUnreadable
                } catch (exception: SramLoadException) {
                    return@withContext RomLaunchResult.LaunchFailedSramProblem(exception)
                }

                LaunchStepLog.mark("save file found")
                // Set before the game reads its .sav, so a restore from the ROM details screen waits for it or is refused
                currentSram = SramSession(sram, saveBackupManager.markGameRunning(rom, sram), isGba = false)

                // Before the backup, which would take a cut save for a good one
                if (!saveBackupManager.settleSave(sram)) {
                    endSramSession()
                    return@withContext RomLaunchResult.LaunchFailedSramProblem(SramLoadException("The last write of ${sram.sramUri} can't be settled"))
                }

                // Before the core reads the .sav, so nothing is writing it: the last game's SaveManager already flushed.
                backUpSram("at game start") { settingsRepository.isSaveBackupOnGameStartEnabled() }
                LaunchStepLog.mark("save backed up")

                val gbaSlotRomConfig = rom.config.gbaSlotConfig
                val gbaSlotType = when (gbaSlotRomConfig) {
                    RomGbaSlotConfig.None -> MelonEmulator.GbaSlotType.NONE
                    is RomGbaSlotConfig.GbaRom -> MelonEmulator.GbaSlotType.GBA_ROM
                    RomGbaSlotConfig.MemoryExpansion -> MelonEmulator.GbaSlotType.MEMORY_EXPANSION
                    RomGbaSlotConfig.RumblePak -> MelonEmulator.GbaSlotType.RUMBLE_PAK
                    RomGbaSlotConfig.MotionPakHomebrew -> MelonEmulator.GbaSlotType.MOTION_PAK_HOMEBREW
                    RomGbaSlotConfig.MotionPakRetail -> MelonEmulator.GbaSlotType.MOTION_PAK_RETAIL
                }

                // Only the DS game's own save has a folder for backups. Without its save the slot stays empty, with a message.
                val gbaSramUri = (gbaSlotRomConfig as? RomGbaSlotConfig.GbaRom)?.savePath?.takeIf { uri -> saveFileWriter.settle(uri.toString()) { false } }

                val loadResult = MelonEmulator.loadRom(
                    romUri = romUri,
                    sramUri = sram.sramUri,
                    gbaSlotType = gbaSlotType,
                    gbaRomUri = (gbaSlotRomConfig as? RomGbaSlotConfig.GbaRom)?.romPath,
                    gbaSramUri = gbaSramUri,
                )
                LaunchStepLog.mark("ROM loaded")
                DebugLog.event { "ROM load result: ${loadResult.name}" }
                val launchReads = if (loadResult.isTerminal || !isActive) null else awaitLaunchReads(romLaunchInfo, luaScripts)?.takeIf { isActive }
                if (launchReads == null) {
                    cameraManager.stopCurrentCameraSource()
                    MelonEmulator.stopEmulation()
                    endSramSession()
                    RomLaunchResult.LaunchFailed(loadResult)
                } else {
                    val (launchInfo, launchScripts) = launchReads
                    messageQueue.start()
                    DebugLog.event { "config active_cheats=${launchInfo.cheats.size}" }
                    MelonEmulator.setupCheats(launchInfo.cheats.toTypedArray())
                    LaunchStepLog.mark("cheats set up")
                    luaScriptSession.setupLuaScripts(launchScripts, areLuaStateLoadsAllowed) { getLuaDataGameKey(launchInfo) }
                    LaunchStepLog.mark("scripts set up")
                    MelonEmulator.startEmulation()
                    LaunchStepLog.mark("emulation started")
                    playTimeTracker.start(rom)

                    RomLaunchResult.LaunchSuccessful(loadResult != MelonEmulator.LoadResult.SUCCESS_GBA_FAILED, gbaCompanionId = 0)
                }
            }
        }
    }

    /** The GBA core takes the game and its save in one setup call; no GBA slot, and its cheats come after the launch, keyed by the loaded ROM's CRC32. */
    private suspend fun CoroutineScope.loadGbaRom(
        rom: Rom,
        romUri: Uri,
        romLaunchInfo: Deferred<RomLaunchInfo>,
        luaScripts: Deferred<LuaScriptStorage.LaunchScripts>,
        areLuaStateLoadsAllowed: Boolean,
        gbaWideView: suspend () -> GbaExpandArea?,
        getLuaDataGameKey: (RomLaunchInfo) -> String?,
    ): RomLaunchResult {
        val configuration = getRomEmulatorConfiguration(rom)
        applyDebugSwitches()
        DebugLog.logConfiguration("rom launch", rom, configuration, 0, settingsRepository)
        LaunchStepLog.mark("configuration read")

        // Held until the game starts or fails, as in loadRom
        synchronized(sessionLock) {
            ensureActive()

            endSramSession()
            val sram = try {
                sramProvider.getSramForRom(rom)
            } catch (exception: RomFolderUnreadableException) {
                DebugLog.warn(DebugLog.TAG, "Not starting the game", exception)
                return RomLaunchResult.LaunchFailedRomFolderUnreadable
            } catch (exception: SramLoadException) {
                return RomLaunchResult.LaunchFailedSramProblem(exception)
            }
            LaunchStepLog.mark("save file found")
            currentSram = SramSession(sram, saveBackupManager.markGameRunning(rom, sram), isGba = true)
            // As in loadRom
            if (!saveBackupManager.settleSave(sram)) {
                endSramSession()
                return RomLaunchResult.LaunchFailedSramProblem(SramLoadException("The last write of ${sram.sramUri} can't be settled"))
            }
            backUpSram("at game start") { settingsRepository.isSaveBackupOnGameStartEnabled() }
            LaunchStepLog.mark("save backed up")

            val isLoaded = MelonEmulator.setupGbaEmulator(configuration, romUri, sram.sramUri, screenshotFrameBufferProvider.frameBuffer())
            LaunchStepLog.mark("ROM loaded")
            DebugLog.event { "GBA ROM load result: $isLoaded" }
            val launchReads = if (!isLoaded || !isActive) null else awaitLaunchReads(romLaunchInfo, luaScripts)?.takeIf { isActive }
            // On the calling thread as in awaitLaunchReads
            val expandArea = if (launchReads == null) null else runBlocking { gbaWideView() }
            // Asked once more, since the player may have left during that wait
            if (launchReads == null || !isActive) {
                MelonEmulator.stopEmulation()
                endSramSession()
                return RomLaunchResult.LaunchFailed(MelonEmulator.LoadResult.GBA_FAILED)
            }

            val (launchInfo, launchScripts) = launchReads
            messageQueue.start()
            // After the core exists and before start(), which loads the scripts
            luaScriptSession.setupLuaScripts(launchScripts, areLuaStateLoadsAllowed) { getLuaDataGameKey(launchInfo) }
            LaunchStepLog.mark("scripts set up")
            // The core exists by now, and the first frame already takes this
            expandArea?.let { applyGbaWideView(it) }
            LaunchStepLog.mark("EXPAND area set")
            MelonEmulator.startEmulation()
            LaunchStepLog.mark("emulation started")
            playTimeTracker.start(rom)
            return RomLaunchResult.LaunchSuccessful(true, MelonEmulator.getGbaCompanionId())
        }
    }

    /** Waits for the reads on the calling thread, as the session lock is held; null if one was cancelled or threw, and what it threw still reaches the launch's scope. */
    private fun awaitLaunchReads(
        romLaunchInfo: Deferred<RomLaunchInfo>,
        luaScripts: Deferred<LuaScriptStorage.LaunchScripts>,
    ): Pair<RomLaunchInfo, LuaScriptStorage.LaunchScripts>? {
        return runCatching { runBlocking { romLaunchInfo.await() to luaScripts.await() } }
            .onSuccess { LaunchStepLog.mark("launch reads waited for") }
            .onFailure { DebugLog.warn(DebugLog.TAG, "Not starting the game, its cheats or scripts weren't read", it) }
            .getOrNull()
    }

    override suspend fun loadFirmware(consoleType: ConsoleType): FirmwareLaunchResult {
        endSramSession()
        return withContext(Dispatchers.IO) {
            val configuration = getFirmwareEmulatorConfiguration(consoleType)
            applyDebugSwitches()
            DebugLog.logConfiguration("firmware launch", null, configuration, null, settingsRepository)
            // Held until the firmware starts or fails, as in loadRom
            synchronized(sessionLock) {
                ensureActive()
                setupEmulator(configuration)
                val result = MelonEmulator.bootFirmware()
                DebugLog.event { "Firmware boot result: ${result.name}" }
                if (result != MelonEmulator.FirmwareLoadResult.SUCCESS || !isActive) {
                    cameraManager.stopCurrentCameraSource()
                    MelonEmulator.stopEmulation()
                    FirmwareLaunchResult.LaunchFailed(result)
                } else {
                    messageQueue.start()
                    luaScriptSession.clearLuaScripts()
                    MelonEmulator.startEmulation()
                    FirmwareLaunchResult.LaunchSuccessful
                }
            }
        }
    }

    override fun setWideView(width: Int, margin: Int) {
        romWideViewWidth = width
        romWideViewMargin = margin
        MelonEmulator.setWideView(width, margin)
        DebugLog.event { "Wide view width: $width margin: $margin" }
    }

    // Off the main thread: the call takes the lock that a frame presentation holds while it waits
    override suspend fun setGbaWideView(area: GbaExpandArea) = withContext(Dispatchers.IO) { applyGbaWideView(area) }

    private fun applyGbaWideView(area: GbaExpandArea) {
        MelonEmulator.setGbaWideView(true, area.side, area.rows, area.offsetX, area.offsetY)
        DebugLog.event { "EXPAND area: ${area.side} columns ${area.rows} rows" }
    }

    override suspend fun updateRomEmulatorConfiguration(rom: Rom) {
        val configuration = getRomEmulatorConfiguration(rom)
        DebugLog.logConfiguration("configuration update", rom, configuration, null, settingsRepository)
        withContext(controlDispatcher) { MelonEmulator.updateEmulatorConfiguration(configuration) }
    }

    override suspend fun updateFirmwareEmulatorConfiguration(consoleType: ConsoleType) {
        val configuration = getFirmwareEmulatorConfiguration(consoleType)
        DebugLog.logConfiguration("configuration update", null, configuration, null, settingsRepository)
        withContext(controlDispatcher) { MelonEmulator.updateEmulatorConfiguration(configuration) }
    }

    // Off the main thread: it waits for the emulator thread to park if a pause was just asked for, which can take a long frame
    override suspend fun getRewindWindow(): RewindWindow = withContext(Dispatchers.IO) {
        MelonEmulator.getRewindWindow()
    }

    override fun areLuaScriptsRunning(): Boolean = luaScriptSession.areLuaScriptsRunning()

    override fun getLuaScripts(): List<LuaScriptStatus> = luaScriptSession.getLuaScripts()

    override fun getLuaScript(scriptId: Int): LuaScriptStatus? = luaScriptSession.getLuaScript(scriptId)

    override fun disableLuaScript(scriptId: Int) = luaScriptSession.disableLuaScript(scriptId)

    override fun enableLuaScript(scriptId: Int): Boolean = luaScriptSession.enableLuaScript(scriptId)

    override fun restartLuaScript(scriptId: Int, optionValues: Map<String, String>): Boolean {
        return luaScriptSession.restartLuaScript(scriptId, optionValues)
    }

    override fun getFps(): Float {
        return MelonEmulator.getFPS()
    }

    override suspend fun pauseEmulator() = withContext(controlDispatcher) {
        DebugLog.event { "Pause" }
        MelonEmulator.pauseEmulation()
        playTimeTracker.pause()
    }

    override suspend fun resumeEmulator() = withContext(controlDispatcher) {
        DebugLog.event { "Resume" }
        MelonEmulator.resumeEmulation()
        playTimeTracker.resume()
    }

    override suspend fun savePlayTime() = withContext(controlDispatcher) {
        playTimeTracker.save()
    }

    override suspend fun resetEmulator() = withContext(controlDispatcher) {
        DebugLog.event { "Reset" }
        MelonEmulator.resetEmulation()
        // A reset from the pause menu also resumes the game
        playTimeTracker.resume()
    }

    override suspend fun updateCheats(cheats: List<Cheat>, romInfo: RomInfo) {
        DebugLog.event { "Cheats updated: ${cheats.size} active" }
        if (romInfo.system != RomSystem.GBA) {
            // Off the main thread, as for GBA below: setCodeList takes the lock a frame presentation holds
            withContext(Dispatchers.IO) { MelonEmulator.setupCheats(cheats.toTypedArray()) }
            return
        }

        // A code that is not read becomes an empty one, which the core counts in its "not read" log line
        val codes = cheats.map { GbaCheatCode.lines(it.code)?.joinToString("\n").orEmpty() }
        // Off the main thread: the call takes the lock that a frame presentation holds while it waits
        withContext(Dispatchers.IO) { MelonEmulator.setupGbaCheats(codes.toTypedArray(), romInfo.headerChecksum.toInt()) }
    }

    override fun getGbaRomCrc32(): UInt? {
        return MelonEmulator.getGbaRomCrc32()
    }

    override suspend fun setupRetroAchievements(achievementData: GameAchievementData) {
        val richPresencePath = if (settingsRepository.isRetroAchievementsRichPresenceEnabled()) {
            achievementData.richPresencePatch
        } else {
            null
        }

        withContext(controlDispatcher) {
            MelonEmulator.setupAchievements(
                achievements = achievementData.lockedAchievements.toTypedArray(),
                leaderboards = achievementData.leaderboards.toTypedArray(),
                richPresenceScript = richPresencePath,
            )
        }
    }

    override suspend fun unloadRetroAchievementsData() = withContext(controlDispatcher) {
        MelonEmulator.unloadRetroAchievementsData()
    }

    override suspend fun loadRewindState(rewindSaveState: RewindSaveState): Boolean = withContext(controlDispatcher) {
        MelonEmulator.loadRewindState(rewindSaveState).also { success ->
            DebugLog.event { "Rewind state loaded (success=$success)" }
            // A GBA game's, as after a state load; a DS game's rewind makes no backup. On this thread, as the resume waits for it but not for the caller
            if (success && currentSram?.isGba == true) {
                backUpSram("after a rewind") { settingsRepository.isSaveBackupOnStateLoadEnabled() }
            }
        }
    }

    override suspend fun saveState(saveStateFileUri: Uri): Boolean = withContext(controlDispatcher) {
        MelonEmulator.saveState(saveStateFileUri).also {
            DebugLog.event { "Save state written to ${getSaveStateName(saveStateFileUri)} (success=$it)" }
        }
    }

    override suspend fun loadState(saveStateFileUri: Uri): Boolean {
        val success = withContext(controlDispatcher) {
            MelonEmulator.loadState(saveStateFileUri).also {
                DebugLog.event { "Save state loaded from ${getSaveStateName(saveStateFileUri)} (success=$it)" }
            }
        }
        // After the load, so the save writer is idle and the backup can't catch a write halfway; callers resume after.
        withContext(Dispatchers.IO) { backUpSram("after a state load") { settingsRepository.isSaveBackupOnStateLoadEnabled() } }
        return success
    }

    /** Backs up the .sav to its save-backups folder; a failed backup is only logged. */
    private fun backUpSram(moment: String, isEnabled: () -> Boolean) {
        try {
            val session = currentSram ?: return
            if (!isEnabled()) {
                return
            }
            if (saveBackupManager.backUpSave(session.location) == SaveBackupManager.BackupResult.Failed) {
                DebugLog.warn(DebugLog.TAG, "Could not back up the save $moment")
            }
        } catch (e: Exception) {
            DebugLog.warn(DebugLog.TAG, "Could not back up the save $moment", e)
        }
    }

    private fun endSramSession() {
        currentSram?.let { saveBackupManager.markGameStopped(it.runningGame) }
        currentSram = null
    }

    /** The save state's file name, without the folder it's in. */
    private fun getSaveStateName(saveStateFileUri: Uri): String {
        return saveStateFileUri.lastPathSegment?.substringAfterLast('/') ?: "?"
    }

    override suspend fun takeScreenshot(): Boolean = withContext(Dispatchers.IO) {
        val size = IntArray(2)
        MelonEmulator.takeScreenshot(size).also { isTaken ->
            if (isTaken) {
                screenshotFrameBufferProvider.setScreenshotSize(size[0], size[1])
            }
        }
    }

    override suspend fun stopEmulator() {
        // Not on the control thread, where a call that waits for the emulator thread can be stuck until this
        withContext(Dispatchers.IO) { MelonEmulator.closeMultiplayerSession() }
        withContext(controlDispatcher) { stopOnControlThread() }
    }

    private fun stopOnControlThread() {
        synchronized(sessionLock) {
            DebugLog.event { "Stop" }
            // First, since the native stop can take seconds
            playTimeTracker.stop()
            MelonEmulator.stopEmulation()
            endSramSession()
            // Written before this returns, so the ROM details screen sees the newest data and a Clear can't be undone by a late write.
            luaScriptSession.saveLuaData()
            luaScriptSession.clearLuaScripts()
            cameraManager.stopCurrentCameraSource()
            // An end event the queue didn't read anymore
            messageQueue.stop { multiplayerWifiLocks.setHeld(false) }
        }
    }

    override fun cleanEmulator() {
        cameraManager.dispose()
        messageQueue.cleanup()
    }

    override fun observeRetroAchievementEvents(): Flow<RAEvent> {
        return achievementsSharedFlow.asSharedFlow()
    }

    // Debug builds only: apply the Debug switches setting before the launch's configuration dump, so logaserror covers it.
    private fun applyDebugSwitches() {
        if (BuildConfig.DEBUG) {
            val debugSwitches = DebugSwitches.parse(settingsRepository.getDebugSwitches())
            MelonEmulator.setDebugSwitches(debugSwitches.toNativeString())
            DebugSwitches.setCurrent(debugSwitches)
            DebugLog.readLogAsError()
            if (debugSwitches.switches.isNotEmpty() || debugSwitches.errors.isNotEmpty()) {
                DebugLog.event {
                    "Debug switches setting: ${debugSwitches.describe().ifEmpty { "none" }}" +
                        if (debugSwitches.errors.isEmpty()) "" else " (ignored: ${debugSwitches.errors.joinToString(", ")})"
                }
            }
        }
    }

    private fun setupEmulator(emulatorConfiguration: EmulatorConfiguration) {
        val firmwareUri = if (emulatorConfiguration.consoleType == ConsoleType.DSi) emulatorConfiguration.dsiFirmwareUri else emulatorConfiguration.dsFirmwareUri
        // A firmware that can't be settled is used as it is: the core checks it, and it holds no game's save
        firmwareUri?.let { uri -> saveFileWriter.settle(uri.toString()) { false } }
        MelonEmulator.setupEmulator(
            emulatorConfiguration = emulatorConfiguration,
            dsiCameraSource = cameraManager,
            screenshotBuffer = screenshotFrameBufferProvider.frameBuffer(),
        )
    }

    private suspend fun getRomEmulatorConfiguration(rom: Rom): EmulatorConfiguration {
        if (rom.system == RomSystem.GBA) {
            // The GBA core uses the sound, pacing and fast-forward settings; no microphone, so the mic stream never opens
            return settingsRepository.getEmulatorConfiguration(isDsBiosRequired = false).copy(micSource = MicSource.NONE)
        }
        val baseConfiguration = settingsRepository.getEmulatorConfiguration()
        val mustUseCustomBios = baseConfiguration.useCustomBios || rom.config.runtimeConsoleType != RuntimeConsoleType.DEFAULT
        return baseConfiguration.copy(
            useCustomBios = mustUseCustomBios,
            showBootScreen = baseConfiguration.showBootScreen && mustUseCustomBios,
            consoleType = getRomOptionOrDefault(rom.config.runtimeConsoleType, baseConfiguration.consoleType),
            doubleArm9Clock = rom.config.doubleArm9Clock,
            micSource = getRomOptionOrDefault(rom.config.runtimeMicSource, baseConfiguration.micSource),
            wideViewWidth = romWideViewWidth,
            wideViewMargin = romWideViewMargin,
        ).run { getPermissionAdjustedConfiguration(this) }
    }

    private suspend fun getFirmwareEmulatorConfiguration(consoleType: ConsoleType): EmulatorConfiguration {
        return settingsRepository.getEmulatorConfiguration().copy(
            consoleType = consoleType,
            useCustomBios = true,
            showBootScreen = true,
        ).run { getPermissionAdjustedConfiguration(this) }
    }

    private fun <T, U> getRomOptionOrDefault(romOption: T, default: U): U where T : RuntimeEnum<T, U> {
        return if (romOption.getDefault() == romOption) {
            default
        } else {
            romOption.getValue()
        }
    }

    private suspend fun getPermissionAdjustedConfiguration(originalConfiguration: EmulatorConfiguration): EmulatorConfiguration {
        if (originalConfiguration.micSource == MicSource.DEVICE) {
            if (!permissionHandler.checkPermission(android.Manifest.permission.RECORD_AUDIO)) {
                return originalConfiguration.copy(micSource = MicSource.NONE)
            }
        }

        return originalConfiguration
    }

}