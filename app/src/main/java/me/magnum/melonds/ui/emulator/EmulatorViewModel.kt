package me.magnum.melonds.ui.emulator

import android.net.Uri
import android.provider.DocumentsContract
import androidx.lifecycle.SavedStateHandle
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.cancel
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.take
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.common.runtime.ScreenshotFrameBufferProvider
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.domain.model.emulator.EmulatorEvent
import me.magnum.melonds.domain.model.emulator.EmulatorSessionUpdateAction
import me.magnum.melonds.domain.model.emulator.FirmwareLaunchResult
import me.magnum.melonds.domain.model.emulator.LuaLayoutChoice
import me.magnum.melonds.domain.model.emulator.RomLaunchInfo
import me.magnum.melonds.domain.model.emulator.RomLaunchResult
import me.magnum.melonds.domain.model.emulator.toLuaLayoutChoices
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutDisplayPair
import me.magnum.melonds.domain.model.layout.ScreenFold
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.WidescreenLaunch
import me.magnum.melonds.domain.model.ui.Orientation
import me.magnum.melonds.domain.repositories.BackgroundRepository
import me.magnum.melonds.domain.repositories.CheatsRepository
import me.magnum.melonds.domain.repositories.ControllerProfilesRepository
import me.magnum.melonds.domain.repositories.LayoutsRepository
import me.magnum.melonds.domain.repositories.RetroAchievementsRepository
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SaveStatesRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.domain.services.EmulatorManager
import me.magnum.melonds.domain.services.MultiplayerManager
import me.magnum.melonds.impl.lua.LuaScriptFolderSync
import me.magnum.melonds.impl.lua.LuaScriptStorage
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LaunchStepLog
import me.magnum.melonds.impl.diagnostics.PerformanceLogger
import me.magnum.melonds.impl.emulator.EmulatorSession
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.layout.UILayoutProvider
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncScheduler
import me.magnum.melonds.impl.roms.GbaExpandGames
import me.magnum.melonds.impl.roms.MovedRomUris
import me.magnum.melonds.ui.emulator.component.RetroAchievementsSubmissionHandler
import me.magnum.melonds.ui.emulator.gbamascot.GbaMascotClosing
import me.magnum.melonds.ui.emulator.gbamascot.GbaMascotPlace
import me.magnum.melonds.ui.emulator.pause.FirmwarePauseMenuOption
import me.magnum.melonds.ui.emulator.lua.LuaSessionRequests
import me.magnum.melonds.ui.emulator.model.EmulatorScreenSettings
import me.magnum.melonds.ui.emulator.model.EmulatorState
import me.magnum.melonds.ui.emulator.model.EmulatorUiEvent
import me.magnum.melonds.ui.emulator.model.LaunchArgs
import me.magnum.melonds.ui.emulator.model.LuaUiEvent
import me.magnum.melonds.ui.emulator.model.LuaUiSetting
import me.magnum.melonds.ui.emulator.model.PauseMenu
import me.magnum.melonds.ui.emulator.model.RAEventUi
import me.magnum.melonds.ui.emulator.model.RumbleEvent
import me.magnum.melonds.ui.emulator.model.ToastEvent
import me.magnum.melonds.domain.model.rewind.RewindSaveState
import me.magnum.melonds.ui.emulator.lua.LuaUiOverrides
import me.magnum.melonds.ui.emulator.multiplayer.MultiplayerController
import me.magnum.melonds.ui.emulator.pause.PauseMenuOption
import me.magnum.melonds.ui.emulator.pause.PauseMenuState
import me.magnum.melonds.ui.emulator.pause.RomPauseMenuOption
import me.magnum.melonds.utils.EventSharedFlow
import java.util.Date
import javax.inject.Inject
import kotlin.coroutines.CoroutineContext
import kotlin.coroutines.EmptyCoroutineContext
import kotlin.time.Duration.Companion.minutes

@HiltViewModel
class EmulatorViewModel @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val romsRepository: RomsRepository,
    private val cheatsRepository: CheatsRepository,
    private val retroAchievementsRepository: RetroAchievementsRepository,
    private val romFileProcessorFactory: RomFileProcessorFactory,
    private val layoutsRepository: LayoutsRepository,
    private val controllerProfilesRepository: ControllerProfilesRepository,
    private val backgroundsRepository: BackgroundRepository,
    private val saveStatesRepository: SaveStatesRepository,
    private val screenshotFrameBufferProvider: ScreenshotFrameBufferProvider,
    private val uiLayoutProvider: UILayoutProvider,
    private val emulatorManager: EmulatorManager,
    private val emulatorSession: EmulatorSession,
    private val multiplayerManager: MultiplayerManager,
    private val retroAchievementsSubmissionHandler: RetroAchievementsSubmissionHandler,
    private val performanceLogger: PerformanceLogger,
    private val luaScriptStorage: LuaScriptStorage,
    private val romMetadataSyncScheduler: RomMetadataSyncScheduler,
    private val builtInPanels: BuiltInPanels,
    private val movedRomUris: MovedRomUris,
    private val gbaExpandGames: GbaExpandGames,
    private val savedStateHandle: SavedStateHandle,
) : ViewModel() {

    private companion object {
        const val KEY_LOST_ROM_FOLDER = "lost_rom_folder"
        // The most play time a killed process loses during play; after a short pause it's up to 30 seconds (PlayTimeTracker). Each save writes the whole library file and sorts the list again, so not shorter
        val PLAY_TIME_SAVE_INTERVAL = 5.minutes
        // One for the process, since all sessions share the emulator
        val startGate = EmulatorStartGate()
        // Outlives the view models, so a session's stop and clean finish after onCleared() returns
        val sessionEndScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    }

    private val sessionCoroutineScope = EmulatorSessionCoroutineScope()
    // Whether the start gate let this session start; one that never started never touched the shared native emulator. Main thread only
    private var hasGateStarted = false
    // Main thread only
    private var pauseMenuJob: Job? = null
    private var settingsUpdateJob: Job? = null
    // The look-up before a screen the pause menu opens
    private var openingScreenJob: Job? = null
    /** The open pause menu, kept here so an activity that is made again shows it instead of resuming the game; main thread only. */
    var openPauseMenu: PauseMenuState? = null
    // Main thread only; a relaunch waits for the one before it, so its stop can't land after the earlier relaunch started a game
    private var relaunchJob: Job? = null
    /** The URI this session was started with and the one its ROM has in the library, as a shortcut can hold an old one; null for other starts. */
    @Volatile
    private var resolvedRomUri: Pair<Uri, Uri>? = null
    private val cheatUpdateMutex = Mutex()

    private val _emulatorState = MutableStateFlow<EmulatorState>(EmulatorState.Uninitialized)
    val emulatorState = _emulatorState.asStateFlow()

    /** The tree URI of the folder the last failed start had no access to; saved, since Android can kill the app under the folder picker. */
    val lostRomFolder: Uri?
        get() = savedStateHandle[KEY_LOST_ROM_FOLDER]

    private val sessionInputMapping = SessionInputMapping(settingsRepository.observeControllerConfiguration(), controllerProfilesRepository, viewModelScope)
    val controllerConfiguration = sessionInputMapping.controllerConfiguration

    private val _rumbleEvent = MutableSharedFlow<RumbleEvent>(extraBufferCapacity = 100, onBufferOverflow = BufferOverflow.DROP_OLDEST)
    val rumbleEvent = _rumbleEvent.asSharedFlow()

    private val _achievementsEvent = MutableSharedFlow<RAEventUi>(extraBufferCapacity = 100, onBufferOverflow = BufferOverflow.SUSPEND)
    val achievementsEvent = _achievementsEvent.asSharedFlow()

    private val _toastEvent = EventSharedFlow<ToastEvent>()
    val toastEvent = _toastEvent.asSharedFlow()

    private val retroAchievementsGameSession = RetroAchievementsGameSession(
        retroAchievementsRepository,
        settingsRepository,
        emulatorSession,
        emulatorManager,
        retroAchievementsSubmissionHandler,
        _achievementsEvent,
        sessionCoroutineScope,
        ::ensureEmulatorIsRunning,
    )
    val integrationEvent = retroAchievementsGameSession.integrationEvent

    val pendingSubmissionsSummary = retroAchievementsSubmissionHandler.getPendingSubmissionsSummaryFlow()

    private val _uiEvent = EventSharedFlow<EmulatorUiEvent>()
    val uiEvent = _uiEvent.asSharedFlow()

    private val saveStateActions = SaveStateActions(
        _emulatorState,
        emulatorManager,
        emulatorSession,
        multiplayerManager,
        saveStatesRepository,
        screenshotFrameBufferProvider,
        _toastEvent,
        _achievementsEvent,
        sessionCoroutineScope,
    )
    val stateSavedEvent = saveStateActions.stateSavedEvent

    val multiplayer = MultiplayerController(multiplayerManager, settingsRepository, sessionCoroutineScope)

    private val _isPlayingWithOthers = MutableStateFlow(false)
    /** Whether multiplayer or online play is on as of the last frame, for fast-forward, which can't wait for the native answer. */
    val isPlayingWithOthers = _isPlayingWithOthers.asStateFlow()

    private val luaSessionRequests = LuaSessionRequests(emulatorManager)
    val luaUiEvent = luaSessionRequests.uiEvent

    /** Script UI overrides, kept in the VM to survive recreation; only the screen uses it, in event order. */
    val luaUiOverrides = LuaUiOverrides()

    /** Current swap state as shown, restored after recreation. */
    var areScreensSwapped = false

    /** The GBA session whose screen was checked against the setting, kept here so that a recreated activity does not undo the player's own move. */
    var screenCheckedSession: EmulatorState.RunningRom? = null

    /** Where the mascot or the game's panel shows beside a GBA game, or null when neither is open; kept here like the checked session. */
    var mascotPlace: GbaMascotPlace? = null

    /** What the player closed beside a GBA game, which stays away until the next session, or null for nothing. */
    var mascotClosing: GbaMascotClosing? = null

    val luaTiltShift = luaSessionRequests.tiltShift
    val luaBloom = luaSessionRequests.bloom
    val luaDepthOfField = luaSessionRequests.depthOfField
    val luaShade = luaSessionRequests.shade
    val luaSun = luaSessionRequests.sun
    val luaWideCamera = luaSessionRequests.wideCamera

    private val sessionLayouts = SessionLayouts(
        settingsRepository,
        layoutsRepository,
        backgroundsRepository,
        uiLayoutProvider,
        emulatorSession,
        luaSessionRequests,
        viewModelScope,
        sessionCoroutineScope,
        ::ensureEmulatorIsRunning,
    )
    val runtimeLayout = sessionLayouts.runtimeLayout
    val expectedLayout = sessionLayouts.expectedLayout
    val runtimeRendererConfiguration = sessionLayouts.runtimeRendererConfiguration
    val mainScreenBackground = sessionLayouts.mainScreenBackground
    val secondaryScreenBackground = sessionLayouts.secondaryScreenBackground

    private val wideViewSession = WideViewSession(
        settingsRepository,
        layoutsRepository,
        romsRepository,
        uiLayoutProvider,
        emulatorManager,
        sessionLayouts.layout,
        viewModelScope,
        sessionCoroutineScope,
        gbaExpandGames,
        ::getLibraryRom,
    )
    val wideCameraState = wideViewSession.wideCameraState

    init {
        LaunchStepLog.mark("view model init")
        // Here and in onCleared(), not in the activity, since this outlives a recreated activity and every way into a game passes here
        romMetadataSyncScheduler.onGameStarted()

        viewModelScope.launch {
            sessionLayouts.layout.filterNotNull().collect {
                uiLayoutProvider.setCurrentLayoutConfiguration(it)
            }
        }
        // Not in the session's scope, which an exit cancels before it waits for the save
        viewModelScope.launch {
            emulatorManager.emulatorEvents.filter { it == EmulatorEvent.SaveFinishing }.collect { _toastEvent.tryEmit(ToastEvent.SaveFinishing) }
        }

        val launchArgs = LaunchArgs.fromSavedStateHandle(savedStateHandle)
        // After an older session's onCleared(), which cleans the shared emulator: a game that gets a task of its own starts before the old screen is gone
        val isStarted = startGate.open(this) {
            hasGateStarted = true
            if (launchArgs != null) {
                launchEmulator(launchArgs)
            } else {
                _uiEvent.tryEmit(EmulatorUiEvent.CloseEmulator)
            }
        }
        if (!isStarted) {
            DebugLog.event { "The game waits for the older session's cleanup" }
        }
    }

    /** Leaves the lost-access error, so an activity recreated under the folder picker doesn't show its dialog again. */
    fun onRomFolderPickerOpened() {
        _emulatorState.value = EmulatorState.Uninitialized
    }

    /** Stops the running game as a switch does, when the screen closes and a new screen starts the next game. */
    fun stopGame() {
        if (_emulatorState.value.isRunning()) {
            // The screen finishes now, so the stop runs in a scope that outlives this view model
            sessionEndScope.launch { stopEmulator() }
        }
    }

    fun relaunchWithNewArgs(args: LaunchArgs) {
        val previousRelaunch = relaunchJob
        relaunchJob = viewModelScope.launch {
            previousRelaunch?.join()
            if (_emulatorState.value.isRunning()) {
                stopEmulator()
            }
            // After the stop has ended, so the old session's stop can't stop the new game
            launchEmulator(args)
        }
    }

    fun onRomLaunchValidated(rom: Rom) {
        viewModelScope.launch {
            // A copy, since the repository changes its ROMs in place and the session keeps its launch config
            launchRom(rom.copy())
        }
    }

    fun onFirmwareLaunchValidated(consoleType: ConsoleType) {
        viewModelScope.launch {
            launchFirmware(consoleType)
        }
    }

    /** Whether the running game or firmware is the one [args] starts. */
    fun isRunning(args: LaunchArgs): Boolean {
        // Once a scan finds another ROM at the launch URI, that URI starts the other ROM
        val resolvedArgs = resolvedRomUri?.takeIf { (uri, _) -> args == LaunchArgs.RomUri(uri) && !romsRepository.hasRomWithUri(uri) }?.let { (_, libraryUri) -> LaunchArgs.RomUri(libraryUri) }
        return (resolvedArgs ?: args).matchesRunningState(_emulatorState.value, movedRomUris::isSameRom)
    }

    private fun launchEmulator(args: LaunchArgs) {
        when (args) {
            is LaunchArgs.RomObject -> loadRom(args.rom)
            is LaunchArgs.RomUri -> loadRom(args.uri)
            is LaunchArgs.RomPath -> loadRom(args.path)
            is LaunchArgs.Firmware -> _emulatorState.value = EmulatorState.ValidatingFirmware(args.consoleType)
        }
    }

    private fun loadRom(rom: Rom) {
        viewModelScope.launch {
            resetEmulatorState(EmulatorState.LoadingRom)
            sessionCoroutineScope.launch {
                _emulatorState.value = EmulatorState.ValidatingRom(rom)
            }
        }
    }

    private fun loadRom(romUri: Uri) {
        viewModelScope.launch {
            resetEmulatorState(EmulatorState.LoadingRom)
            sessionCoroutineScope.launch {
                val rom = romsRepository.getRomAtUri(romUri)
                if (rom != null) {
                    resolvedRomUri = romUri to rom.uri
                    _emulatorState.value = EmulatorState.ValidatingRom(rom)
                } else {
                    _emulatorState.value = EmulatorState.RomNotFoundError(romUri.toString())
                }
            }
        }
    }

    private fun loadRom(romPath: String) {
        viewModelScope.launch {
            resetEmulatorState(EmulatorState.LoadingRom)
            sessionCoroutineScope.launch {
                val rom = romsRepository.getRomAtPath(romPath)
                if (rom != null) {
                    _emulatorState.value = EmulatorState.ValidatingRom(rom)
                } else {
                    _emulatorState.value = EmulatorState.RomNotFoundError(romPath)
                }
            }
        }
    }

    private suspend fun launchRom(rom: Rom) = coroutineScope {
        LaunchStepLog.mark("launchRom")
        startEmulatorSession(EmulatorSession.SessionType.RomSession(rom))
        LaunchStepLog.mark("session started")
        val areCheatsAllowed = areCheatsAllowed()
        val areLuaScriptsAllowed = emulatorSession.areLuaScriptsAllowed()
        // Both beside the rest of the launch, which needs them only after the ROM load
        val romLaunchInfo = async(Dispatchers.IO) { readRomLaunchInfo(rom, areCheatsAllowed) }
        val luaScripts = async(Dispatchers.IO) { readLuaScripts(rom, areLuaScriptsAllowed) }
        sessionLayouts.startObservingMainScreenBackground()
        sessionLayouts.startObservingSecondaryScreenBackground()
        sessionLayouts.startObservingRuntimeInputLayoutConfiguration()
        sessionLayouts.startObservingRendererConfiguration()
        startObservingEmulatorEvents()
        retroAchievementsGameSession.startObservingAchievementEvents()
        // A GBA game has no wide 3D view, but EXPAND
        val (isGbaExpanded, gbaRom) = if (rom.system == RomSystem.GBA) wideViewSession.getGbaExpandLaunch(rom) else false to null
        val (widescreenLaunch, newestRom) = if (gbaRom != null) WidescreenLaunch.OFF to gbaRom else wideViewSession.getWidescreenLaunch(rom)
        LaunchStepLog.mark("widescreen launch read")
        // The game starts as wide as its remembered zoom needs, so one that starts zoomed out isn't resized right after boot
        val launchRenderZoom = wideViewSession.renderZoom
        val screensSwapped = newestRom.config.screensSwapped
        sessionLayouts.startObservingLayoutForRom(rom, widescreenLaunch, screensSwapped, isGbaExpanded)
        // The library's copy, since after a process death the launch brings back the ROM from before the player's last pick
        sessionInputMapping.setRomProfileId(newestRom.config.controllerProfileId)
        wideViewSession.startObservingWideViewWidth(widescreenLaunch, launchRenderZoom)
        if (isGbaExpanded) {
            wideViewSession.startObservingGbaExpand(newestRom.config.mods, sessionLayouts.expectedLayout, ensureEmulatorIsRunning())
        }
        retroAchievementsGameSession.startRetroAchievementsSession(rom)

        LaunchStepLog.mark("observers started")
        // Before the scripts run, so their requests come after it
        luaSessionRequests.send(LuaUiEvent.SessionStarted(screensSwapped))
        LaunchStepLog.mark("before loadRom")
        val result = emulatorManager.loadRom(
            rom,
            romLaunchInfo,
            luaScripts,
            emulatorSession.areSaveStateLoadsAllowed(),
            // With the camera zoomed out the core renders wider (and taller) than the layout shows
            widescreenLaunch.getRenderWidth(widescreenLaunch.viewWidth, launchRenderZoom),
            widescreenLaunch.getRenderMargin(widescreenLaunch.viewWidth, launchRenderZoom),
            { if (isGbaExpanded) wideViewSession.awaitGbaExpandArea() else null },
        )
        when (result) {
            is RomLaunchResult.LaunchFailedRomNotFound,
            is RomLaunchResult.LaunchFailedRomNotSupported,
            is RomLaunchResult.LaunchFailedSramProblem,
            is RomLaunchResult.LaunchFailed -> {
                _emulatorState.value = EmulatorState.RomLoadError
            }
            is RomLaunchResult.LaunchFailedRomFolderUnreadable -> {
                _emulatorState.value = EmulatorState.RomFolderUnreadableError
            }
            is RomLaunchResult.LaunchFailedRomFolderAccessLost -> {
                // A ROM's parentTreeUri can name a subfolder, but the access is given for the tree's root
                savedStateHandle[KEY_LOST_ROM_FOLDER] = rom.parentTreeUri?.let { DocumentsContract.buildTreeDocumentUri(it.authority, DocumentsContract.getTreeDocumentId(it)) }
                _emulatorState.value = EmulatorState.RomFolderAccessLostError
            }
            is RomLaunchResult.LaunchSuccessful -> {
                if (!result.isGbaLoadSuccessful) {
                    _toastEvent.tryEmit(ToastEvent.GbaLoadFailed)
                }
                _emulatorState.value = EmulatorState.RunningRom(rom, result.gbaCompanionId)
                romsRepository.setRomLastPlayed(rom, Date())
                startSavingPlayTime()
                updatePerformanceLoggingSession(_emulatorState.value)
                // A GBA game's cheat key needs the loaded core, so its cheats go on after the launch
                if (rom.system == RomSystem.GBA) {
                    onCheatsChanged()
                }
            }
        }
    }

    /** For a kill in the middle of a long game; the emulator manager saves the play time on longer pauses and each stop by itself. */
    private fun startSavingPlayTime() {
        sessionCoroutineScope.launch {
            while (true) {
                delay(PLAY_TIME_SAVE_INTERVAL)
                emulatorManager.savePlayTime()
            }
        }
    }

    private fun launchFirmware(consoleType: ConsoleType) {
        viewModelScope.launch {
            resetEmulatorState(EmulatorState.LoadingFirmware)
            startEmulatorSession(EmulatorSession.SessionType.FirmwareSession(consoleType))
            // The firmware has no saved swap, so it starts unswapped instead of keeping the last game's
            luaSessionRequests.send(LuaUiEvent.SessionStarted(screensSwapped = false))
            sessionCoroutineScope.launch {
                sessionLayouts.startObservingMainScreenBackground()
                sessionLayouts.startObservingSecondaryScreenBackground()
                sessionLayouts.startObservingRuntimeInputLayoutConfiguration()
                sessionLayouts.startObservingRendererConfiguration()
                sessionLayouts.startObservingLayoutForFirmware()
                startObservingEmulatorEvents()

                val result = emulatorManager.loadFirmware(consoleType)
                when (result) {
                    is FirmwareLaunchResult.LaunchFailed -> {
                        _emulatorState.value = EmulatorState.FirmwareLoadError(result.reason)
                    }
                    FirmwareLaunchResult.LaunchSuccessful -> {
                        _emulatorState.value = EmulatorState.RunningFirmware(consoleType)
                        updatePerformanceLoggingSession(_emulatorState.value)
                    }
                }
            }
        }
    }

    fun setSystemOrientation(orientation: Orientation) {
        uiLayoutProvider.updateCurrentOrientation(orientation)
    }

    fun setUiSize(width: Int, height: Int) {
        uiLayoutProvider.updateUiSize(width, height)
    }

    fun setUiInsets(insets: Insets) {
        uiLayoutProvider.updateUiInsets(insets)
    }

    fun setGameButtonsHidden(areHidden: Boolean) {
        uiLayoutProvider.setGameButtonsHidden(areHidden)
    }

    fun setScreenFolds(folds: List<ScreenFold>) {
        uiLayoutProvider.updateFolds(folds)
    }

    /** The started game shows, or its launch card is gone. */
    fun onLaunchShown() {
        sessionLayouts.clearExpectedLayout()
    }

    fun setConnectedDisplays(displays: LayoutDisplayPair) {
        uiLayoutProvider.updateDisplays(displays)
    }

    fun onSettingsChanged() {
        val currentState = _emulatorState.value
        updatePerformanceLoggingSession(currentState)
        settingsUpdateJob = sessionCoroutineScope.launch {
            // The core tries Vulkan again too once another renderer was picked
            if (settingsRepository.getVideoRenderer().first() != VideoRenderer.VULKAN) {
                performanceLogger.forgetVulkanFailure()
            }
            val sessionUpdateActions = emulatorSession.updateRetroAchievementsSettings(
                retroAchievementsRepository.isUserAuthenticated(),
                settingsRepository.isRetroAchievementsHardcoreEnabled(),
            )

            when (currentState) {
                is EmulatorState.RunningRom -> {
                    val launchedRom = currentState.rom
                    val newestConfig = (getLibraryRom(launchedRom) ?: launchedRom).config
                    val liveConfig = launchedRom.config.withLiveSettingsOf(newestConfig)
                    sessionLayouts.setRomLayoutId(liveConfig.layoutId)
                    sessionInputMapping.setRomProfileId(liveConfig.controllerProfileId)
                    emulatorManager.updateRomEmulatorConfiguration(launchedRom.copy(config = liveConfig))
                }
                is EmulatorState.RunningFirmware -> emulatorManager.updateFirmwareEmulatorConfiguration(currentState.console)
                else -> {
                    // Do nothing
                }
            }

            dispatchSessionUpdateActions(sessionUpdateActions)
            // Settings can turn cheats off, or delete or replace the imported ones; after the hardcore update, which can block them
            onCheatsChanged()
        }
    }

    /** Starts or stops performance logging when the setting is toggled while the emulator runs. */
    private fun updatePerformanceLoggingSession(currentState: EmulatorState) {
        val sessionName = getPerformanceLogSessionName(currentState) ?: return
        if (settingsRepository.isPerformanceLoggingEnabled()) {
            if (!performanceLogger.isSessionActive()) {
                performanceLogger.startSession(sessionName)
            }
        } else {
            performanceLogger.stopSession()
        }
    }

    private fun getPerformanceLogSessionName(state: EmulatorState): String? {
        return when (state) {
            is EmulatorState.RunningRom -> state.rom.name
            is EmulatorState.RunningFirmware -> "firmware_${state.console.name}"
            else -> null
        }
    }

    fun onCheatsChanged() {
        val rom = (_emulatorState.value as? EmulatorState.RunningRom)?.rom ?: return

        sessionCoroutineScope.launch {
            // One update at a time, in call order, so the last one sets the newest list
            cheatUpdateMutex.withLock {
                getRomInfo(rom)?.let {
                    val cheats = if (areCheatsAllowed()) cheatsRepository.getRomEnabledCheatsAfterChanges(it) else emptyList()
                    emulatorManager.updateCheats(cheats, it)
                }
            }
        }
    }

    fun pauseEmulator(showPauseMenu: Boolean) {
        // One menu per press: a second request while the first is still on its way is dropped
        if (showPauseMenu && pauseMenuJob?.isActive == true) return
        saveStateActions.onPauseRequested()
        val job = sessionCoroutineScope.launch {
            emulatorManager.pauseEmulator()
            if (showPauseMenu) {
                getPauseMenu()?.let { _uiEvent.emit(EmulatorUiEvent.ShowPauseMenu(it)) }
            }
        }
        if (showPauseMenu) {
            pauseMenuJob = job
        }
    }

    /** What the pause menu offers now, null when nothing runs. */
    private suspend fun getPauseMenu(): PauseMenu? = when (val state = _emulatorState.value) {
        is EmulatorState.RunningRom -> {
            val options = RomPauseMenuOption.entries.filter {
                filterRomPauseMenuOption(it, state.rom)
            }
            PauseMenu(state.rom.name, options, settingsRepository.getPerformanceOverlaySettings().isEnabled, state.rom.system)
        }
        is EmulatorState.RunningFirmware -> PauseMenu(null, FirmwarePauseMenuOption.entries, null, null)
        else -> null
    }

    /** What the open pause menu offers once the settings the player came back from are applied. */
    suspend fun getPauseMenuAfterChanges(): PauseMenu? {
        settingsUpdateJob?.join()
        return getPauseMenu()
    }

    /** The running game's save state slots for the pause menu, listed off the main thread; none for the firmware or an unreadable folder. */
    suspend fun loadSaveStateSlots(): List<SaveStateSlot> = saveStateActions.loadSaveStateSlots()

    /** Switches the performance overlay on or off from the pause menu; the caller reapplies the overlay's settings. */
    fun setPerformanceOverlayEnabled(enabled: Boolean) {
        settingsRepository.setPerformanceOverlayEnabled(enabled)
    }

    fun onScreenPaused() {
        retroAchievementsGameSession.onScreenPaused()
    }

    fun onScreenResumed() {
        retroAchievementsGameSession.onScreenResumed()
    }

    fun resumeEmulator() {
        sessionCoroutineScope.launch {
            emulatorManager.resumeEmulator()
        }
    }

    fun resetEmulator() {
        if (_emulatorState.value.isRunning()) {
            sessionCoroutineScope.launch {
                emulatorManager.resetEmulator()
                _achievementsEvent.emit(RAEventUi.Reset)
            }
        }
    }

    fun exitEmulator(force: Boolean = false) {
        if (!force && retroAchievementsSubmissionHandler.hasPendingSubmissions()) {
            _uiEvent.tryEmit(EmulatorUiEvent.ShowPendingSubmissionsDialog)
            retroAchievementsSubmissionHandler.retrySubmissionsImmediately()
        } else {
            stopEmulatorAndExit()
        }
    }

    private suspend fun stopEmulator() {
        endSession()
        viewModelScope.launch {
            _achievementsEvent.emit(RAEventUi.Reset)
        }
        screenshotFrameBufferProvider.clearBuffer()
    }

    private fun stopEmulatorAndExit() {
        // The screen stays until the stop has ended, so the next game can't start before it
        sessionEndScope.launch {
            endSession()
            _uiEvent.tryEmit(EmulatorUiEvent.CloseEmulator)
        }
    }

    /** Ends the session's Lua UI events and performance log, then stops its jobs and, off the main thread, the native instance. */
    private suspend fun endSession() {
        endSessionTracking()
        // Stop session jobs (RA heartbeat, FPS) so they don't outlive the native instance
        sessionCoroutineScope.cancel()
        emulatorManager.stopEmulator()
    }

    private fun endSessionTracking() {
        luaSessionRequests.endSession()
        performanceLogger.stopSession()
        performanceLogger.forgetVulkanFailure()
    }

    fun onPauseMenuOptionSelected(option: PauseMenuOption) {
        when (option) {
            is RomPauseMenuOption -> {
                when (option) {
                    RomPauseMenuOption.SETTINGS -> _uiEvent.tryEmit(EmulatorUiEvent.OpenScreen.SettingsScreen)
                    RomPauseMenuOption.GAME_SETTINGS -> openGameSettings()
                    // The menu's States tab picks the slot and calls saveStateToSlot or loadStateFromSlot
                    RomPauseMenuOption.SAVE_STATE,
                    RomPauseMenuOption.LOAD_STATE,
                    // A page of the menu's Tools tab
                    RomPauseMenuOption.MULTIPLAYER -> Unit
                    RomPauseMenuOption.REWIND -> {
                        sessionCoroutineScope.launch {
                            if (refuseWhilePlayingWithOthers()) {
                                emulatorManager.resumeEmulator()
                                return@launch
                            }
                            val rewindWindow = emulatorManager.getRewindWindow()
                            _uiEvent.emit(EmulatorUiEvent.ShowRewindWindow(rewindWindow, settingsRepository.getRewindWindowPosition()))
                        }
                    }
                    RomPauseMenuOption.CHEATS -> {
                        (_emulatorState.value as? EmulatorState.RunningRom)?.let {
                            openingScreenJob = sessionCoroutineScope.launch {
                                val romInfo = getRomInfo(it.rom)
                                _uiEvent.tryEmit(if (romInfo != null) EmulatorUiEvent.OpenScreen.CheatsScreen(romInfo) else EmulatorUiEvent.ReturnToPauseMenu)
                            }
                        }
                    }
                    RomPauseMenuOption.MODS -> _uiEvent.tryEmit(EmulatorUiEvent.ShowLuaScripts(emulatorManager.getLuaScripts()))
                    RomPauseMenuOption.VIEW_ACHIEVEMENTS -> _uiEvent.tryEmit(EmulatorUiEvent.ShowAchievementList)
                    RomPauseMenuOption.SWAP_SCREENS,
                    RomPauseMenuOption.MOVE_TO_OTHER_SCREEN -> swapScreensFromPauseMenu()
                    RomPauseMenuOption.RESET -> resetEmulator()
                    RomPauseMenuOption.EXIT -> exitEmulator(force = false)
                }
            }
            is FirmwarePauseMenuOption -> {
                when (option) {
                    FirmwarePauseMenuOption.SETTINGS -> _uiEvent.tryEmit(EmulatorUiEvent.OpenScreen.SettingsScreen)
                    FirmwarePauseMenuOption.SWAP_SCREENS -> swapScreensFromPauseMenu()
                    FirmwarePauseMenuOption.RESET -> resetEmulator()
                    FirmwarePauseMenuOption.EXIT -> {
                        stopEmulatorAndExit()
                    }
                }
            }
        }
    }

    /** The player went back to the pause menu before the screen picked there was ready. */
    fun cancelOpeningScreen() {
        openingScreenJob?.cancel()
    }

    private fun openGameSettings() {
        val rom = (_emulatorState.value as? EmulatorState.RunningRom)?.rom ?: return
        openingScreenJob = sessionCoroutineScope.launch {
            val libraryRom = getLibraryRom(rom)
            if (libraryRom != null) {
                _uiEvent.emit(EmulatorUiEvent.OpenScreen.GameSettingsScreen(libraryRom))
            } else {
                // A scan removed it while the menu was open, so the menu stops offering it
                _uiEvent.emit(EmulatorUiEvent.ReturnToPauseMenu)
            }
        }
    }

    /** The player swapped the screens by hand, so the game starts that way next time. */
    fun onPlayerSwappedScreens(screensSwapped: Boolean) {
        val rom = (_emulatorState.value as? EmulatorState.RunningRom)?.rom ?: return
        viewModelScope.launch {
            // The config may have changed since launch, so the newest one is updated
            val currentRom = getLibraryRom(rom) ?: return@launch
            if (currentRom.config.screensSwapped != screensSwapped) {
                romsRepository.updateRomConfig(currentRom, currentRom.config.copy(screensSwapped = screensSwapped))
            }
        }
    }

    private fun swapScreensFromPauseMenu() {
        _uiEvent.tryEmit(EmulatorUiEvent.SwapScreens)
        // Like a reset, it's done straight from the menu, so the game goes on
        resumeEmulator()
    }

    fun onOpenRewind() {
        if (!settingsRepository.isRewindEnabled()) {
            _toastEvent.tryEmit(ToastEvent.RewindNotEnabled)
            return
        }

        if (!emulatorSession.areSaveStateLoadsAllowed()) {
            _toastEvent.tryEmit(ToastEvent.RewindNotAvailableWhileRAHardcoreModeEnabled)
            return
        }

        sessionCoroutineScope.launch {
            if (refuseWhilePlayingWithOthers()) return@launch
            saveStateActions.onPauseRequested()
            emulatorManager.pauseEmulator()
            val rewindWindow = emulatorManager.getRewindWindow()
            _uiEvent.emit(EmulatorUiEvent.ShowRewindWindow(rewindWindow, settingsRepository.getRewindWindowPosition()))
        }
    }

    /** Tells the player that something isn't available now if multiplayer or online play is on. */
    private suspend fun refuseWhilePlayingWithOthers(): Boolean {
        return multiplayerManager.isPlayingWithOthers().also { if (it) onRefusedWhilePlayingWithOthers() }
    }

    fun onRefusedWhilePlayingWithOthers() {
        _toastEvent.tryEmit(ToastEvent.NotAvailableWhilePlayingWithOthers)
    }

    fun rewindToState(rewindSaveState: RewindSaveState) {
        sessionCoroutineScope.launch {
            emulatorManager.loadRewindState(rewindSaveState)
        }
    }

    fun saveStateToSlot(slot: SaveStateSlot) = saveStateActions.saveStateToSlot(slot)

    fun loadStateFromSlot(slot: SaveStateSlot) = saveStateActions.loadStateFromSlot(slot)

    fun doQuickSave() = saveStateActions.doQuickSave()

    fun doQuickLoad() = saveStateActions.doQuickLoad()

    /** Deletes the slot's save state and screenshot off the main thread; returns the slots after it (empty if they couldn't be listed), or null when the delete failed. */
    suspend fun deleteSaveStateSlot(slot: SaveStateSlot): List<SaveStateSlot>? = saveStateActions.deleteSaveStateSlot(slot)

    private fun resetEmulatorState(newState: EmulatorState) {
        endSessionTracking()
        sessionCoroutineScope.notifyNewSessionStarted()
        resolvedRomUri = null
        openPauseMenu = null
        multiplayer.reset()
        _isPlayingWithOthers.value = false
        emulatorSession.reset()
        retroAchievementsGameSession.forgetSessionJob()
        _emulatorState.value = newState
        sessionLayouts.reset()
        sessionInputMapping.reset()
        wideViewSession.reset()
    }

    private fun startObservingEmulatorEvents() {
        sessionCoroutineScope.launch {
            emulatorManager.emulatorEvents.collect {
                when (it) {
                    is EmulatorEvent.RumbleStart -> _rumbleEvent.tryEmit(RumbleEvent.RumbleStart(it.duration))
                    EmulatorEvent.RumbleStop -> _rumbleEvent.tryEmit(RumbleEvent.RumbleStop)
                    is EmulatorEvent.VulkanFailed -> {
                        performanceLogger.onVulkanFailed(it.wasRunning, it.fallback)
                        _toastEvent.tryEmit(if (it.fallback == VideoRenderer.OPENGL) ToastEvent.VulkanFailed else ToastEvent.VulkanAndOpenGlFailed)
                    }
                    EmulatorEvent.SaveWriteFailed -> _toastEvent.tryEmit(ToastEvent.SaveWriteFailed)
                    EmulatorEvent.SaveFinishing -> { /* The toast is shown from init */ }
                    is EmulatorEvent.PlayingWithOthersChanged -> _isPlayingWithOthers.value = it.isPlaying
                    is EmulatorEvent.LuaScriptStopped -> luaSessionRequests.send(LuaUiEvent.ScriptStopped(it.scriptId, it.scriptName, it.error))
                    is EmulatorEvent.LuaSwapScreens -> luaSessionRequests.send(LuaUiEvent.Request(LuaUiSetting.SWAP_SCREENS, it.scriptId, it.swapped))
                    is EmulatorEvent.LuaShowControls -> luaSessionRequests.send(LuaUiEvent.Request(LuaUiSetting.SHOW_CONTROLS, it.scriptId, it.visible))
                    is EmulatorEvent.LuaFastForward -> luaSessionRequests.send(LuaUiEvent.Request(LuaUiSetting.FAST_FORWARD, it.scriptId, it.enabled))
                    is EmulatorEvent.LuaSetLayout -> luaSessionRequests.onLayoutRequest(it.scriptId, it.optionKey)
                    is EmulatorEvent.LuaTiltShift -> luaSessionRequests.onTiltShiftRequest(it.scriptId, it.tiltShift)
                    is EmulatorEvent.LuaBloom -> luaSessionRequests.onBloomRequest(it.scriptId, it.bloom)
                    is EmulatorEvent.LuaDepthOfField -> luaSessionRequests.onDepthOfFieldRequest(it.scriptId, it.depthOfField)
                    is EmulatorEvent.LuaShade -> luaSessionRequests.onShadeRequest(it.scriptId, it.shade)
                    is EmulatorEvent.LuaSun -> luaSessionRequests.onSunRequest(it.scriptId, it.sun)
                    is EmulatorEvent.LuaWideCamera -> luaSessionRequests.onWideCameraRequest(it.scriptId, it.request)
                    // Like after the player's load, the achievements' primed and progress indicators start over
                    EmulatorEvent.LuaStateLoaded -> _achievementsEvent.tryEmit(RAEventUi.Reset)
                    is EmulatorEvent.Stop -> {
                        when (it.reason) {
                            EmulatorEvent.Stop.Reason.GBAModeNotSupported -> _toastEvent.tryEmit(ToastEvent.GbaModeNotSupported)
                            EmulatorEvent.Stop.Reason.BadExceptionRegion -> _toastEvent.tryEmit(ToastEvent.InternalError)
                            EmulatorEvent.Stop.Reason.PowerOff -> { /* no-op */ }
                        }
                        stopEmulatorAndExit()
                    }
                }
            }
        }
    }

    /** The camera in [session] needs the core rendered for [zoom]; one from an earlier session is dropped. */
    fun onWideCameraRenderZoomNeeded(session: Int, zoom: Float) = wideViewSession.onWideCameraRenderZoomNeeded(session, zoom)

    /** The player picked [zoom] in [session]; the camera starts there next time; one from an earlier session is dropped. */
    fun onWideCameraZoomPicked(session: Int, zoom: Float) = wideViewSession.onWideCameraZoomPicked(session, zoom)

    /** Syncs the ROM's script list with its linked folder, saving it to the ROM config if it changed, and reads the enabled scripts if [areAllowed]. */
    private suspend fun readLuaScripts(rom: Rom, areAllowed: Boolean): LuaScriptStorage.LaunchScripts {
        // The ROM given may be an older copy whose config would put back stale values, so the newest one is looked up here, synced and saved
        val libraryRom = getLibraryRom(rom)
        val config = (libraryRom ?: rom).config
        val mods = config.mods
        val listing = mods.luaScriptFolder?.let { luaScriptStorage.listScripts(it) }
        LaunchStepLog.mark("scripts listed")
        val folderScriptNames = listing?.scripts?.map { it.name }
        val syncedScripts = LuaScriptFolderSync.sync(mods.luaScripts, mods.luaScriptFolder != null, folderScriptNames, listing?.isComplete ?: true)
        if (libraryRom != null && syncedScripts != mods.luaScripts) {
            romsRepository.updateRomConfig(libraryRom, config.copy(mods = mods.copy(luaScripts = syncedScripts)))
        }
        return luaScriptStorage.readForLaunch(mods.luaScriptFolder, listing, if (areAllowed) syncedScripts.filter { it.enabled } else emptyList())
    }

    /** The library's copy of [rom] with the newest config, or null for a ROM opened from outside the library. */
    private suspend fun getLibraryRom(rom: Rom): Rom? {
        return romsRepository.getLibraryRom(rom)
    }

    private fun readRomHeader(rom: Rom): RomInfo? {
        return romFileProcessorFactory.getFileRomProcessorForDocument(rom.uri)?.getRomInfo(rom)
    }

    /** Reads the ROM's header and, if [areCheatsAllowed], its cheats; a GBA game's cheats need the loaded core, so they go on after the launch. */
    private suspend fun readRomLaunchInfo(rom: Rom, areCheatsAllowed: Boolean): RomLaunchInfo {
        val romInfo = readRomHeader(rom)
        LaunchStepLog.mark("ROM info read")
        val hasCheats = romInfo != null && areCheatsAllowed && rom.system != RomSystem.GBA
        val cheats = if (hasCheats) cheatsRepository.getRomEnabledCheats(romInfo) else emptyList()
        LaunchStepLog.mark("cheats read")
        return RomLaunchInfo(romInfo?.gameCode, cheats)
    }

    /** For a GBA game, null until its core is loaded: its cheats are keyed by the whole ROM's CRC32, since a ROM hack keeps its base game's header. */
    private suspend fun getRomInfo(rom: Rom): RomInfo? = withContext(Dispatchers.IO) {
        val romInfo = readRomHeader(rom)
        if (rom.system == RomSystem.GBA) {
            emulatorManager.getGbaRomCrc32()?.let { romInfo?.copy(headerChecksum = it) }
        } else {
            romInfo
        }
    }

    /** Whether a Lua script is running; cheap enough to call for every motion event. */
    fun areLuaScriptsRunning(): Boolean {
        return emulatorManager.areLuaScriptsRunning()
    }

    /** Switches a script off for this session only, from the pause menu. */
    fun disableLuaScript(scriptId: Int) {
        emulatorManager.disableLuaScript(scriptId)
        // Native doesn't send a stop event for this one, so the screen is told here to undo what the script changed
        val scriptName = emulatorManager.getLuaScript(scriptId)?.name ?: return
        luaSessionRequests.send(LuaUiEvent.ScriptStopped(scriptId, scriptName, error = null))
    }

    /** Switches a stopped script back on for this session only; returns false if it already runs. */
    fun enableLuaScript(scriptId: Int): Boolean {
        if (!emulatorManager.enableLuaScript(scriptId)) {
            return false
        }
        // Sent before anything the script asks for in on_load(), which only runs once the emulator resumes
        luaSessionRequests.send(LuaUiEvent.ScriptStarted(scriptId))
        return true
    }

    /** Saves new option values to the ROM config and restarts the script with them; returns false if it cannot run. */
    fun setLuaScriptOptions(scriptId: Int, optionValues: Map<String, String>): Boolean {
        val script = emulatorManager.getLuaScript(scriptId) ?: return false
        val wasRunning = script.isRunning
        if (!emulatorManager.restartLuaScript(scriptId, optionValues)) {
            return false
        }
        // Native sends no stop event for a restart, so what the script changed is undone here, as if it was switched off and on again
        if (wasRunning) {
            luaSessionRequests.send(LuaUiEvent.ScriptStopped(scriptId, script.name, error = null))
        }
        luaSessionRequests.send(LuaUiEvent.ScriptStarted(scriptId))

        val rom = (_emulatorState.value as? EmulatorState.RunningRom)?.rom ?: return true
        val savedValues = emulatorManager.getLuaScript(scriptId)?.optionValues ?: optionValues
        viewModelScope.launch {
            // The config may have changed since launch (the script list is synced then), so the newest one is updated
            val currentRom = getLibraryRom(rom) ?: return@launch
            val mods = currentRom.config.mods
            val luaScripts = mods.luaScripts.map {
                if (it.fileName == script.name) it.copy(options = it.options + savedValues) else it
            }
            if (luaScripts != mods.luaScripts) {
                romsRepository.updateRomConfig(currentRom, currentRom.config.copy(mods = mods.copy(luaScripts = luaScripts)))
            }
        }
        return true
    }

    /** The player's layouts of the session's system, for the layout options in the script options dialog. */
    fun getLuaLayoutChoices(): Flow<List<LuaLayoutChoice>> {
        val system = if (emulatorSession.isGbaSession()) RomSystem.GBA else RomSystem.DS
        return layoutsRepository.getLayouts(system).map { it.toLuaLayoutChoices() }
    }

    fun getScreenSettings(): EmulatorScreenSettings {
        return EmulatorScreenSettings(
            isSustainedPerformanceModeEnabled = settingsRepository.isSustainedPerformanceModeEnabled(),
            isFramePacingEnabled = settingsRepository.isFramePacingVsyncEnabled(),
            isDisplayLock60HzEnabled = settingsRepository.isFramePacingLock60HzEnabled(),
            performanceOverlay = settingsRepository.getPerformanceOverlaySettings(),
        )
    }

    fun isStatusBarShown(): Boolean {
        return settingsRepository.showStatusBar()
    }

    private fun areCheatsAllowed(): Boolean {
        return settingsRepository.areCheatsEnabled() && emulatorSession.areCheatsEnabled()
    }

    /** Whether the running game is a GBA game, which has one screen and none of the DS-only features. */
    fun isGbaSession(): Boolean {
        return emulatorSession.isGbaSession()
    }

    /** The emulator's frame rate over its last 30 frames; safe to call from any thread. */
    fun getFps(): Float {
        return emulatorManager.getFps()
    }

    private suspend fun filterRomPauseMenuOption(option: RomPauseMenuOption, rom: Rom): Boolean {
        return when (option) {
            // The settings of a ROM outside the library aren't saved
            RomPauseMenuOption.GAME_SETTINGS -> getLibraryRom(rom) != null
            RomPauseMenuOption.REWIND -> settingsRepository.isRewindEnabled() && emulatorSession.areSaveStateLoadsAllowed()
            RomPauseMenuOption.LOAD_STATE -> emulatorSession.areSaveStateLoadsAllowed()
            RomPauseMenuOption.CHEATS -> emulatorSession.areCheatsEnabled()
            // Only while this session loaded a script, even if they have all been switched off since
            RomPauseMenuOption.MODS -> emulatorSession.areLuaScriptsAllowed() && emulatorManager.getLuaScripts().isNotEmpty()
            RomPauseMenuOption.VIEW_ACHIEVEMENTS -> emulatorSession.areRetroAchievementsEnabled()
            RomPauseMenuOption.MULTIPLAYER -> false
            // A GBA game has one screen
            RomPauseMenuOption.SWAP_SCREENS -> !emulatorSession.isGbaSession()
            RomPauseMenuOption.MOVE_TO_OTHER_SCREEN -> emulatorSession.isGbaSession() && builtInPanels.getBottomPanelId() != null
            else -> true
        }
    }

    private fun ensureEmulatorIsRunning(): Flow<Unit> {
        return _emulatorState.filter { it.isRunning() }.take(1).map { }
    }

    private suspend fun startEmulatorSession(sessionType: EmulatorSession.SessionType) {
        val isUserAuthenticatedInRetroAchievements = retroAchievementsRepository.isUserAuthenticated()
        val isRetroAchievementsHardcoreModeEnabled = settingsRepository.isRetroAchievementsHardcoreEnabled()
        emulatorSession.startSession(
            areRetroAchievementsEnabled = isUserAuthenticatedInRetroAchievements,
            isRetroAchievementsHardcoreModeEnabled = isRetroAchievementsHardcoreModeEnabled,
            sessionType = sessionType,
        )
    }

    private suspend fun dispatchSessionUpdateActions(actions: List<EmulatorSessionUpdateAction>) {
        actions.forEach {
            when (it) {
                EmulatorSessionUpdateAction.DisableRetroAchievements -> {
                    retroAchievementsGameSession.disable()
                }
                EmulatorSessionUpdateAction.EnableRetroAchievements -> {
                    (emulatorSession.currentSessionType() as? EmulatorSession.SessionType.RomSession)?.rom?.let { currentRom ->
                        retroAchievementsGameSession.startRetroAchievementsSession(currentRom)
                    }
                }
                EmulatorSessionUpdateAction.NotifyRetroAchievementsModeSwitch -> {
                    _toastEvent.tryEmit(ToastEvent.CannotSwitchRetroAchievementsMode)
                }
            }
        }
    }

    override fun onCleared() {
        super.onCleared()
        var isCleanupStarted = false
        try {
            performanceLogger.stopSession()
            // Cancelled first, so a launch still running sees it and doesn't start the game
            sessionCoroutineScope.cancel()
            val manager = emulatorManager
            val isNativeStopNeeded = hasGateStarted
            sessionEndScope.launch {
                try {
                    // A screen that closed while the game loaded, or a task removed from Recents, never stopped it; a second stop is harmless
                    if (isNativeStopNeeded) {
                        manager.stopEmulator()
                    }
                    // On the main thread: it releases the camera sources
                    manager.cleanEmulator()
                    DebugLog.event { "Emulator cleaned" }
                    romMetadataSyncScheduler.onGameEnded()
                } finally {
                    // Last, so a waiting session starts after all of this session's cleanup; also after a failed cleanup, or every later
                    // game would wait
                    startGate.release(this@EmulatorViewModel)
                }
            }
            isCleanupStarted = true
        } finally {
            if (!isCleanupStarted) {
                startGate.release(this)
            }
        }
    }

    private class EmulatorSessionCoroutineScope : CoroutineScope {
        // Empty until the first session starts, so a launch before it runs on Dispatchers.Default, not the main thread
        private var currentCoroutineContext: CoroutineContext = EmptyCoroutineContext

        override val coroutineContext: CoroutineContext get() = currentCoroutineContext

        fun notifyNewSessionStarted() {
            cancel()
            currentCoroutineContext = SupervisorJob() + Dispatchers.Main.immediate
        }

        fun cancel() {
            currentCoroutineContext.cancel()
        }
    }
}