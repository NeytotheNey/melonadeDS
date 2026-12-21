package me.magnum.melonds.ui.emulator

import android.app.ActivityManager
import android.app.ActivityOptions
import android.content.Context
import android.content.DialogInterface
import android.content.Intent
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.hardware.display.DisplayManager
import android.hardware.input.InputManager
import android.media.AudioManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.util.Log
import android.view.Display
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.View
import android.view.Window
import android.view.WindowManager
import android.view.inspector.WindowInspector
import android.widget.Toast
import androidx.activity.OnBackPressedCallback
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.annotation.StringRes
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.remember
import androidx.compose.runtime.mutableStateOf
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.isGone
import androidx.core.view.isInvisible
import androidx.core.view.isVisible
import androidx.lifecycle.DEFAULT_ARGS_KEY
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.lifecycle.viewmodel.MutableCreationExtras
import androidx.window.layout.FoldingFeature
import androidx.window.layout.WindowInfoTracker
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import dagger.hilt.android.AndroidEntryPoint
import kotlin.math.abs
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filterIsInstance
import kotlinx.coroutines.launch
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.R
import me.magnum.melonds.common.PermissionHandler
import me.magnum.melonds.databinding.ActivityEmulatorBinding
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.InputConfig
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.emulator.LuaScriptStatus
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenFold
import me.magnum.melonds.domain.model.rewind.RewindWindowPosition
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomGbaSlotConfig
import me.magnum.melonds.domain.model.ui.Orientation
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.extensions.cancelTouches
import me.magnum.melonds.extensions.find60HzMode
import me.magnum.melonds.extensions.setLayoutOrientation
import me.magnum.melonds.extensions.setupGameSystemBars
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.PerformanceLogger
import me.magnum.melonds.impl.emulator.LifecycleOwnerProvider
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.GameTaskPlacement
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.impl.layout.devicemapper.defaultDisplayLaunchOptions
import me.magnum.melonds.impl.system.AppForegroundStateObserver
import me.magnum.melonds.impl.system.CompanionApps
import me.magnum.melonds.impl.system.DualScreenLayoutController
import me.magnum.melonds.parcelables.RomInfoParcelable
import me.magnum.melonds.parcelables.RomParcelable
import me.magnum.melonds.ui.cheats.CheatsActivity
import me.magnum.melonds.ui.common.pixel.toPixelPalette
import me.magnum.melonds.ui.common.rom.EmulatorLaunchValidatorDelegate
import me.magnum.melonds.ui.emulator.component.EmulatorAudioFocusManager
import me.magnum.melonds.ui.emulator.component.EmulatorOverlayTracker
import me.magnum.melonds.ui.emulator.input.ConnectedControllerManager
import me.magnum.melonds.ui.emulator.input.EmulatorMotionManager
import me.magnum.melonds.ui.emulator.input.EmulatorRumbleManager
import me.magnum.melonds.ui.emulator.input.FrontendInputHandler
import me.magnum.melonds.ui.emulator.input.INativeInputListener
import me.magnum.melonds.ui.emulator.camera.WideCameraController
import me.magnum.melonds.ui.emulator.camera.CameraStickReader
import me.magnum.melonds.ui.emulator.input.InputProcessor
import me.magnum.melonds.ui.emulator.input.MelonTouchHandler
import me.magnum.melonds.ui.emulator.model.EmulatorOverlay
import me.magnum.melonds.ui.emulator.model.EmulatorState
import me.magnum.melonds.ui.emulator.model.EmulatorUiEvent
import me.magnum.melonds.ui.emulator.model.LaunchArgs
import me.magnum.melonds.ui.emulator.model.PauseMenu
import me.magnum.melonds.ui.emulator.model.RAEventUi
import me.magnum.melonds.ui.emulator.model.RewindWindowState
import me.magnum.melonds.ui.emulator.model.RumbleEvent
import me.magnum.melonds.ui.emulator.model.RuntimeInputLayoutConfiguration
import me.magnum.melonds.ui.emulator.model.LuaUiEvent
import me.magnum.melonds.ui.emulator.model.LuaUiSetting
import me.magnum.melonds.ui.emulator.ui.LuaScriptOptionsDialog
import me.magnum.melonds.ui.emulator.ui.LuaScriptOptionsDialogState
import me.magnum.melonds.ui.emulator.ui.LuaScriptsDialog
import me.magnum.melonds.ui.emulator.model.ToastEvent
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlayController
import me.magnum.melonds.ui.emulator.pause.PauseMenuActions
import me.magnum.melonds.ui.emulator.pause.PauseMenuTouchBlocker
import me.magnum.melonds.ui.emulator.pause.PixelPauseMenu
import me.magnum.melonds.ui.emulator.pause.PixelPauseMenuState
import me.magnum.melonds.ui.emulator.render.ExternalPresentation
import me.magnum.melonds.ui.emulator.render.FrameRenderCoordinator
import me.magnum.melonds.ui.emulator.rewind.model.RewindWindow
import me.magnum.melonds.ui.emulator.ui.AchievementListDialog
import me.magnum.melonds.ui.emulator.ui.AchievementUpdatesUi
import me.magnum.melonds.ui.emulator.ui.PendingSubmissionsDialog
import me.magnum.melonds.ui.emulator.ui.RewindWindowUi
import me.magnum.melonds.ui.layouteditor.model.LayoutTarget
import me.magnum.melonds.ui.romdetails.RomDetailsActivity
import me.magnum.melonds.ui.settings.SettingsActivity
import me.magnum.melonds.ui.theme.MelonTheme
import javax.inject.Inject

@AndroidEntryPoint
class EmulatorActivity : AppCompatActivity() {
    companion object {
        const val KEY_ROM = "rom"
        const val KEY_PATH = "PATH"
        const val KEY_URI = "uri"
        const val KEY_BOOT_FIRMWARE_CONSOLE = "boot_firmware_console"
        const val KEY_BOOT_FIRMWARE_ONLY = "boot_firmware_only"
        const val KEY_FROM_LIBRARY = "from_library"
        /** Set on every start from our UI; on a device with a second screen a start without it runs in a task of its own. */
        const val KEY_FROM_OUR_UI = "from_our_ui"
        private const val KEY_HANDED_OVER = "handed_over"
        // On the start that gave a game a task of its own, so it never moves again
        private const val KEY_OWN_TASK_RESTART = "own_task_restart"
        private const val STATE_KEEPS_OTHER_SCREEN_FREE = "keeps_other_screen_free"
        // How far the left stick has to be pushed to count as the player moving, for the WideMelon camera's return to center
        private const val LEFT_STICK_MOVE_THRESHOLD = 0.3f
        // How often the shader build message reads the native progress while the screen is shown
        private const val SHADER_BUILD_POLL_MS = 250L
        // A move takes about 120 ms on the Retroid Pocket Duo
        private const val MOVE_SETTLE_MS = 400L
        private const val FOCUS_REPAIR_MS = 50L
        // A companion app that comes to the front later than this after a move keeps the focus, as it may be the player's touch
        private const val COMPANION_START_MS = 1500L
        private const val FOCUS_RETRY_MS = 200L

        fun getRomEmulatorActivityIntent(context: Context, rom: Rom): Intent {
            return Intent(context, EmulatorActivity::class.java).apply {
                putExtra(KEY_ROM, RomParcelable(rom))
            }
        }

        fun getFirmwareEmulatorActivityIntent(context: Context, consoleType: ConsoleType): Intent {
            return Intent(context, EmulatorActivity::class.java).apply {
                putExtra(KEY_BOOT_FIRMWARE_ONLY, true)
                putExtra(KEY_BOOT_FIRMWARE_CONSOLE, consoleType.ordinal)
            }
        }
    }

    private lateinit var binding: ActivityEmulatorBinding
    private val viewModel: EmulatorViewModel by viewModels(
        extrasProducer = {
            val extras = MutableCreationExtras(defaultViewModelCreationExtras)
            // Inject intent data into view-model creation extras to make it accessible through the SavedStateHandle
            intent.data?.let { dataUri ->
                val existingExtras = extras[DEFAULT_ARGS_KEY]?.let { Bundle(it) } ?: Bundle()
                existingExtras.putString(KEY_URI, dataUri.toString())
                extras[DEFAULT_ARGS_KEY] = existingExtras
            }
            extras
        }
    )

    @Inject
    lateinit var secondaryDisplaySelector: SecondaryDisplaySelector

    @Inject
    lateinit var deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper

    @Inject
    lateinit var builtInPanels: BuiltInPanels

    @Inject
    lateinit var companionApps: CompanionApps

    @Inject
    lateinit var permissionHandler: PermissionHandler

    @Inject
    lateinit var lifecycleOwnerProvider: LifecycleOwnerProvider

    @Inject
    lateinit var appForegroundStateObserver: AppForegroundStateObserver

    @Inject
    lateinit var performanceLogger: PerformanceLogger

    @Inject
    lateinit var settingsRepository: SettingsRepository

    @Inject
    lateinit var dualScreenLayoutController: DualScreenLayoutController

    private var presentation: ExternalPresentation? = null
    // Set when onCreate() passed its start on (to the emulator that is already alive, or to a task of its own) and finished at once, before the views exist
    private var isForwardedAway = false
    /** True when a game in a task of its own replaces this one, so DualScreenLayoutController does not treat the finish as a game exit. */
    var isReplacedByNewGame = false
        private set
    /** True while a GBA game runs: no presentation, and DualScreenLayoutController keeps our other screens off the other display. */
    var keepsOtherScreenFree = false
        private set
    // The session and display last reported to DualScreenLayoutController, so our menus close when a GBA session starts or moves, not at a return to it
    private var reportedFreeScreen: String? = null
    // The start "Stop emulation?" waits to answer, null when it is not open; the answer may end the session, so nothing is closed until then
    private var pendingLaunchIntent: Intent? = null
    private var stopQuestion: DialogInterface? = null
    // One frame later, after a display move the activity reports the new display, and a start's onNewIntent() has shown its stop question
    private val reportFreeScreen = Runnable {
        // The intent changes only with a confirmed switch, so it names the session from its first frame on
        val freeScreen = "$keepsOtherScreenFree ${ContextCompat.getDisplayOrDefault(this).displayId} ${LaunchArgs.fromIntent(intent)}"
        if (GbaScreenPlacement.reportsFreeScreen(freeScreen != reportedFreeScreen, isActivityStarted, pendingLaunchIntent != null)) {
            reportedFreeScreen = freeScreen
            dualScreenLayoutController.onFreeScreenChanged(this)
        }
        moveNewGbaSessionToItsScreen()
    }
    // The target of the move that runs, or null; a further move waits until it is over
    private var moveDisplayId: Int? = null
    // True until the game took the focus back from the companion app, or the app had its time to start
    private var isCompanionStarted = false
    private val stopWaitingForCompanion = Runnable { isCompanionStarted = false }
    private val takeFocusFromCompanion = Runnable {
        val isResumed = lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)
        if (GbaScreenPlacement.takesFocusFromCompanion(isCompanionStarted, isTopResumed, isResumed, pendingLaunchIntent != null)) {
            runCatching { getSystemService<ActivityManager>()?.moveTaskToFront(taskId, 0) }
                .onFailure { DebugLog.warn("EmulatorActivity", "Could not take the focus back from the companion app", it) }
            retryTakingFocus()
        }
    }
    private val finishMove = Runnable {
        val isOnTargetDisplay = ContextCompat.getDisplayOrDefault(this).displayId == moveDisplayId
        moveDisplayId = null
        takeFocusFromCompanion.run()
        if (isOnTargetDisplay) {
            handler.removeCallbacks(repairLostFocus)
            repairLostFocus.run()
        }
    }
    private val repairLostFocus = Runnable {
        val hasFocusedWindow = WindowInspector.getGlobalWindowViews().any { it.hasWindowFocus() }
        if (GbaScreenPlacement.needsFocusRepair(isTopResumed, hasFocusedWindow, hasTwoPanels = builtInPanels.getBottomPanelId() != null)) {
            askForFocusAgain()
        }
    }
    // False while another app on the other screen has the player's input, also when this activity is resumed
    private var isTopResumed = false
    // After Android moves the task to another display with no configuration change, a pause and a resume are all the activity gets
    private val refreshAfterResume = Runnable {
        if (isActivityStarted) {
            updateDisplays()
        }
    }
    // Set first thing in onStart(): the lifecycle registry moves only after it returns
    private var isActivityStarted = false
    private var displayLock60HzEnabled = false

    private lateinit var handler: Handler
    private val displayListener = object : DisplayManager.DisplayListener {

        override fun onDisplayAdded(displayId: Int) {
            updateDisplays()
        }

        override fun onDisplayRemoved(displayId: Int) {
            updateDisplays()
        }

        override fun onDisplayChanged(displayId: Int) {
            updateDisplays()
        }
    }

    private val connectedControllerManager = ConnectedControllerManager()
    private lateinit var emulatorLaunchValidatorDelegate: EmulatorLaunchValidatorDelegate
    private lateinit var emulatorRumbleManager: EmulatorRumbleManager
    private lateinit var emulatorMotionManager: EmulatorMotionManager
    private lateinit var audioFocusManager: EmulatorAudioFocusManager
    private lateinit var frameRenderCoordinator: FrameRenderCoordinator
    private lateinit var mainScreenRenderer: DSRenderer
    private lateinit var melonTouchHandler: MelonTouchHandler
    private lateinit var nativeInputListener: INativeInputListener
    private lateinit var performanceOverlay: PerformanceOverlayController
    // The WideMelon camera, shared by every surface through frameRenderCoordinator; its window goes to the scripts as well
    private val wideCameraController = WideCameraController(
        // Picked on the render thread, remembered for the game from the main one
        onZoomPicked = { session, zoom -> runOnUiThread { viewModel.onWideCameraZoomPicked(session, zoom) } },
        onCameraChanged = { x, zoom, y -> MelonEmulator.updateWideCamera(x, zoom, y) },
        // Asked once per presented frame while the camera is on, which keeps the native field read running for a known Pokemon game
        gameScene = { MelonEmulator.getGameScene() },
        // Asked for on the render thread, turned into the core's render width from the main one
        onRenderZoomNeeded = { session, zoom -> runOnUiThread { viewModel.onWideCameraRenderZoomNeeded(session, zoom) } },
    )
    // Whether the right stick is free to pan the camera, which it isn't while it's mapped to an input
    private var isRightStickFreeForCamera = true
    private val cameraStickReader = CameraStickReader()
    private val frontendInputHandler = object : FrontendInputHandler() {
        var fastForwardEnabled = false
            private set
        private var fastForwardHoldActive = false
        /** Whether fast-forward runs, by toggle or hold input; only the toggle shows on the on-screen button. */
        val isFastForwardActive: Boolean
            get() = fastForwardEnabled || fastForwardHoldActive
        var microphoneEnabled = true
            private set

        override fun onSoftInputTogglePressed() {
            viewModel.luaUiOverrides.onPlayerChanged(LuaUiSetting.SHOW_CONTROLS)
            toggleSoftInputVisibility()
        }

        fun toggleSoftInputVisibility() {
            binding.viewLayoutControls.toggleSoftInputVisibility()
            presentation?.layoutView?.toggleSoftInputVisibility()
        }

        override fun onPausePressed() {
            viewModel.pauseEmulator(true)
        }

        override fun onFastForwardPressed() {
            viewModel.luaUiOverrides.onPlayerChanged(LuaUiSetting.FAST_FORWARD)
            setFastForwardEnabled(!fastForwardEnabled)
        }

        override fun onFastForwardHoldPressed() {
            setFastForwardHoldActive(true)
        }

        override fun onFastForwardHoldReleased() {
            setFastForwardHoldActive(false)
        }

        /** Sets the fast-forward toggle, for Lua scripts and for restoring it when they stop. */
        fun setFastForwardFromScript(enabled: Boolean) {
            if (fastForwardEnabled != enabled) {
                setFastForwardEnabled(enabled)
            }
        }

        /** Turns fast-forward off when a session starts, re-applying requests this session's scripts already made. */
        fun resetFastForward() {
            fastForwardHoldActive = false
            setFastForwardEnabled(viewModel.luaUiOverrides.getScriptValue(LuaUiSetting.FAST_FORWARD) ?: false)
        }

        /** Stops a held fast-forward when key events stop reaching the input handler, since the release may never arrive. */
        fun releaseFastForwardHold() {
            setFastForwardHoldActive(false)
        }

        private fun setFastForwardEnabled(enabled: Boolean) {
            fastForwardEnabled = enabled
            binding.viewLayoutControls.setLayoutComponentToggleState(LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, fastForwardEnabled)
            presentation?.layoutView?.setLayoutComponentToggleState(LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, fastForwardEnabled)
            applyFastForwardState()
        }

        private fun setFastForwardHoldActive(active: Boolean) {
            // Skip key repeats, which send the press again while the key is held
            if (fastForwardHoldActive == active) {
                return
            }
            fastForwardHoldActive = active
            applyFastForwardState()
        }

        private fun applyFastForwardState() {
            val active = isFastForwardActive
            DebugLog.event { "Fast-forward ${if (active) "on" else "off"} (toggle=$fastForwardEnabled, hold=$fastForwardHoldActive)" }
            MelonEmulator.setFastForwardEnabled(active)
            frameRenderCoordinator.setFastForwardActive(active)
            updateDisplayModeLock(ContextCompat.getDisplayOrDefault(this@EmulatorActivity))
        }

        override fun onMicrophonePressed() {
            microphoneEnabled = !microphoneEnabled
            binding.viewLayoutControls.setLayoutComponentToggleState(LayoutComponent.BUTTON_MICROPHONE_TOGGLE, microphoneEnabled)
            presentation?.layoutView?.setLayoutComponentToggleState(LayoutComponent.BUTTON_MICROPHONE_TOGGLE, microphoneEnabled)
            MelonEmulator.setMicrophoneEnabled(microphoneEnabled)
        }

        override fun onResetPressed() {
            viewModel.resetEmulator()
        }

        override fun onSwapScreens() {
            swapScreensForPlayer()
        }

        override fun onQuickSave() {
            viewModel.doQuickSave()
        }

        override fun onQuickLoad() {
            viewModel.doQuickLoad()
        }

        override fun onRewind() {
            viewModel.onOpenRewind()
        }

        // InputProcessor leaves out a held key's repeats, so each press is one step
        override fun onCameraZoomPressed() {
            wideCameraController.onZoomPress()
        }
    }
    private val settingsLauncher = registerForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        viewModel.onSettingsChanged()
        applyScreenSettings()
        // Leave the game paused if the pause menu was shown while away (e.g. audio focus lost to a phone call)
        if (!activeOverlays.hasActiveOverlays()) {
            viewModel.resumeEmulator()
        }
    }
    private val cheatsLauncher = registerForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        viewModel.onCheatsChanged()
        if (!activeOverlays.hasActiveOverlays()) {
            viewModel.resumeEmulator()
        }
    }
    private val permissionRequestLauncher = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        lifecycleScope.launch {
            it.keys.forEach { permission ->
                permissionHandler.notifyPermissionStatusUpdated(permission)
            }
        }
    }
    private val backPressedCallback = object : OnBackPressedCallback(false) {
        override fun handleOnBackPressed() {
            handleBackPressed()
        }
    }

    private val rewindWindowState = mutableStateOf<RewindWindowState>(RewindWindowState.Hidden)
    // Whether an overlay is open, which keeps the game paused
    private val isGamePausedByOverlay = MutableStateFlow(false)
    private val showAchievementList = mutableStateOf(false)
    private val luaScriptsDialogState = mutableStateOf<List<LuaScriptStatus>?>(null)
    private val luaScriptOptionsDialogState = mutableStateOf<LuaScriptOptionsDialogState?>(null)
    private val showPendingSubmissionsDialog = mutableStateOf(false)
    // A new state per open, kept here so the menu can move between the presentation and this window without losing it
    private val pauseMenuState = mutableStateOf<PixelPauseMenuState?>(null)
    private val isPauseMenuOnPresentation = mutableStateOf(false)
    // Ends a held on-screen button or drag under the menu
    private val cancelTouchesUnderPauseMenu = Runnable {
        if (pauseMenuState.value != null && !isFinishing && !isDestroyed) {
            binding.root.cancelTouches()
            presentation?.takeIf { it.isShowing }?.cancelTouches()
        }
    }
    private val pauseMenuActions = PauseMenuActions(
        onResume = { runFromPauseMenu { viewModel.resumeEmulator() } },
        onOptionSelected = { option -> runFromPauseMenu { viewModel.onPauseMenuOptionSelected(option) } },
        onSaveToSlot = { slot -> runFromPauseMenu { viewModel.saveStateToSlot(slot) } },
        onLoadFromSlot = { slot -> runFromPauseMenu { viewModel.loadStateFromSlot(slot) } },
        onPerformanceOverlayChanged = { enabled ->
            viewModel.setPerformanceOverlayEnabled(enabled)
            performanceOverlay.applySettings(viewModel.getScreenSettings().performanceOverlay)
        },
        onDeleteSlot = { slot -> viewModel.deleteSaveStateSlot(slot) },
        loadSlots = { viewModel.loadSaveStateSlots() },
    )

    private val activeOverlays = EmulatorOverlayTracker(
        onOverlaysCleared = {
            frameRenderCoordinator.setPausedByOverlay(false)
            isGamePausedByOverlay.value = false
            disableScreenTimeOut()
            performanceOverlay.setMenusOpen(false)
            presentation?.setPauseOverlayVisibility(false)
            // Closing the last overlay resumes the game, so ask for audio focus again in case it was lost for good while paused
            if (lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED) && !isFinishing) {
                audioFocusManager.requestFocus()
            }
        },
        onOverlaysPresent = {
            // Key events aren't forwarded to the input handler while overlays are shown, so the hold's release would be lost
            frontendInputHandler.releaseFastForwardHold()
            // Nor the camera's sticks and D-pad
            wideCameraController.releaseHeldInput()
            enableScreenTimeOut()
            presentation?.setPauseOverlayVisibility(true)
            performanceOverlay.setMenusOpen(true)
            frameRenderCoordinator.setPausedByOverlay(true)
            isGamePausedByOverlay.value = true
        }
    )

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Before the view model exists, so this instance loads nothing
        if (savedInstanceState == null && handOverToLiveEmulator()) {
            isForwardedAway = true
            finish()
            return
        }
        // Before the view model exists, so nothing has loaded
        val taskToLeave = if (savedInstanceState == null) findTaskToLeave(intent) else null
        if (taskToLeave != null) {
            DebugLog.event { "The game gets a task of its own; task $taskId closes" }
            isForwardedAway = true
            finish()
            taskToLeave.finishAndRemoveTask()
            startInOwnTask(intent)
            return
        }
        // A recreated activity whose ROM (by URI) is still loading again keeps the screen as it was, with no presentation flash
        keepsOtherScreenFree = savedInstanceState?.getBoolean(STATE_KEEPS_OTHER_SCREEN_FREE) ?: false
        handler = Handler(mainLooper)
        // Make the volume keys control the game's volume, even when no sound is playing at that moment
        volumeControlStream = AudioManager.STREAM_MUSIC
        audioFocusManager = EmulatorAudioFocusManager(this, handler) {
            // Pause behind the pause menu when something else takes the audio; the player resumes from the menu
            if (viewModel.emulatorState.value.isRunning() && !activeOverlays.hasActiveOverlays() && !isFinishing) {
                viewModel.pauseEmulator(true)
            }
        }
        lifecycleOwnerProvider.setCurrentLifecycleOwner(this)
        binding = ActivityEmulatorBinding.inflate(layoutInflater)
        supportRequestWindowFeature(Window.FEATURE_NO_TITLE)
        setContentView(binding.root)
        val emulatorViewModel = viewModel
        // The FPS is read on the overlay's sampler thread
        performanceOverlay = PerformanceOverlayController(this, binding.performanceOverlay, binding.viewLayoutControls) { emulatorViewModel.getFps() }
        setupFullscreen()
        ViewCompat.setOnApplyWindowInsetsListener(binding.root) { _, windowInsets ->
            val insets = windowInsets.getInsets(WindowInsetsCompat.Type.displayCutout())
            // Keep the performance overlay clear of the status bar when it's shown
            performanceOverlay.setSafeInsets(windowInsets.getInsets(WindowInsetsCompat.Type.displayCutout() or WindowInsetsCompat.Type.statusBars()))
            // The layouts ignore the status bar, so only the controls are nudged out from under it
            binding.viewLayoutControls.setTopSystemBarInset(windowInsets.getInsets(WindowInsetsCompat.Type.statusBars()).top)

            val uiInsets = Insets(insets.left, insets.top, insets.right, insets.bottom)
            viewModel.setUiInsets(uiInsets)

            // The insets are consumed here, so pass them on to the Compose overlays (achievement popups) directly
            ViewCompat.dispatchApplyWindowInsets(binding.layoutCompose, windowInsets)
            WindowInsetsCompat.CONSUMED
        }

        onBackPressedDispatcher.addCallback(backPressedCallback)

        emulatorLaunchValidatorDelegate = EmulatorLaunchValidatorDelegate(this, object : EmulatorLaunchValidatorDelegate.Callback {
            override fun onRomValidated(rom: Rom) {
                viewModel.onRomLaunchValidated(rom)
            }

            override fun onFirmwareValidated(consoleType: ConsoleType) {
                viewModel.onFirmwareLaunchValidated(consoleType)
            }

            override fun onValidationAborted() {
                finish()
            }
        })
        emulatorRumbleManager = EmulatorRumbleManager(this, lifecycleScope, connectedControllerManager)
        emulatorMotionManager = EmulatorMotionManager(this, lifecycleScope, connectedControllerManager)
        frameRenderCoordinator = FrameRenderCoordinator()
        frameRenderCoordinator.wideCameraController = wideCameraController
        melonTouchHandler = MelonTouchHandler(wideCameraController)
        mainScreenRenderer = DSRenderer(this)
        binding.surfaceMain.apply {
            setRenderer(mainScreenRenderer)
        }
        // Marks surface recreations in the performance log, to match them with graphics memory changes
        binding.surfaceMain.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(holder: SurfaceHolder) {
                performanceLogger.logEvent("surface_created")
            }

            override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
                performanceLogger.logEvent("surface_changed", "${width}x$height")
            }

            override fun surfaceDestroyed(holder: SurfaceHolder) {
                performanceLogger.logEvent("surface_destroyed")
            }
        })

        binding.viewLayoutControls.setLayoutComponentViewBuilderFactory(RuntimeLayoutComponentViewBuilderFactory())
        binding.viewLayoutControls.apply {
            setFrontendInputHandler(frontendInputHandler)
            setSystemInputHandler(melonTouchHandler)
            setFrameWidthProvider { mainScreenRenderer.frameShownTopScreenWidth }
            setWideWindowProvider { mainScreenRenderer.frameWideWindow }
            onGameButtonsHiddenChanged = { viewModel.setGameButtonsHidden(it) }
            // A recreated activity's views start unswapped, so put back the shown swap before any Lua event is handled
            if (viewModel.areScreensSwapped) {
                swapScreens()
            }
        }

        val layoutChangeListener = View.OnLayoutChangeListener { _, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom ->
            val oldWith = oldRight - oldLeft
            val oldHeight = oldBottom - oldTop

            val newWidth = right - left
            val newHeight = bottom - top

            if (newWidth != oldWith || newHeight != oldHeight) {
                updateRendererScreenAreas()
                viewModel.setUiSize(newWidth, newHeight)
            }
        }
        binding.viewLayoutControls.addOnLayoutChangeListener(layoutChangeListener)

        updateOrientation(resources.configuration)
        disableScreenTimeOut()

        binding.layoutCompose.setContent {
            MelonTheme {
                val achievementsViewModel = viewModels<EmulatorRetroAchievementsViewModel>().value

                LaunchedEffect(Unit) {
                    viewModel.achievementsEvent.filterIsInstance<RAEventUi.Reset>().collect {
                        achievementsViewModel.onSessionReset()
                    }
                }

                AchievementUpdatesUi(viewModel)

                RewindWindowUi(
                    state = rewindWindowState.value,
                    onRewindSaveStateSelected = { state ->
                        viewModel.rewindToState(state)
                        closeRewindWindow()
                    },
                    onDismiss = ::closeRewindWindow,
                )

                if (showAchievementList.value) {
                    AchievementListDialog(
                        viewModel = achievementsViewModel,
                        onDismiss = {
                            activeOverlays.removeActiveOverlay(EmulatorOverlay.ACHIEVEMENTS_DIALOG)
                            viewModel.resumeEmulator()
                            showAchievementList.value = false
                        }
                    )
                }

                luaScriptsDialogState.value?.let { scripts ->
                    LuaScriptsDialog(
                        scripts = scripts,
                        onDisableScript = viewModel::disableLuaScript,
                        onEnableScript = viewModel::enableLuaScript,
                        onOpenOptions = ::openLuaScriptOptionsDialog,
                        onDismiss = ::closeLuaScriptsDialog,
                    )
                }

                luaScriptOptionsDialogState.value?.let { state ->
                    val layouts by remember { viewModel.getLuaLayoutChoices() }.collectAsState(initial = null)
                    LuaScriptOptionsDialog(
                        state = state,
                        layouts = layouts,
                        onSave = { values ->
                            viewModel.setLuaScriptOptions(state.scriptId, values)
                            closeLuaScriptOptionsDialog()
                        },
                        onDismiss = ::closeLuaScriptOptionsDialog,
                    )
                }

                pauseMenuState.value?.let { menu ->
                    if (isPauseMenuOnPresentation.value) {
                        // The game stays visible here, but its controls get no touches while the menu is open below
                        PauseMenuTouchBlocker()
                    } else {
                        key(menu) {
                            PixelPauseMenu(menu, pauseMenuActions)
                        }
                    }
                }

                if (showPendingSubmissionsDialog.value) {
                    PendingSubmissionsDialog(
                        pendingSubmissionsSummaryFlow = viewModel.pendingSubmissionsSummary,
                        onExit = { viewModel.exitEmulator(force = true) },
                        onCancel = {
                            activeOverlays.removeActiveOverlay(EmulatorOverlay.PENDING_SUBMISSION_CONFIRM_EXIT)
                            viewModel.resumeEmulator()
                            showPendingSubmissionsDialog.value = false
                        }
                    )
                }
            }
        }

        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                permissionHandler.observePermissionRequests().collect {
                    permissionRequestLauncher.launch(arrayOf(it))
                }
            }
        }

        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.runtimeLayout.collectLatest {
                    setupSoftInput(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.controllerConfiguration.collect {
                    setupInputHandling(it)
                    connectedControllerManager.setCurrentControllerConfiguration(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                connectedControllerManager.controllersState.collect {
                    binding.viewLayoutControls.setConnectedControllersState(it)
                    presentation?.layoutView?.setConnectedControllersState(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.mainScreenBackground.collectLatest {
                    mainScreenRenderer.setBackground(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.secondaryScreenBackground.collectLatest {
                    presentation?.updateBackground(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.runtimeRendererConfiguration.collectLatest {
                    mainScreenRenderer.updateRendererConfiguration(it)
                    presentation?.updateRendererConfiguration(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.luaTiltShift.collect {
                    mainScreenRenderer.tiltShift = it
                    presentation?.updateTiltShift(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.luaBloom.collect {
                    mainScreenRenderer.bloom = it
                    presentation?.updateBloom(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.luaDepthOfField.collect {
                    mainScreenRenderer.depthOfField = it
                    presentation?.updateDepthOfField(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.luaShade.collect {
                    mainScreenRenderer.shade = it
                    presentation?.updateShade(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.luaSun.collect {
                    mainScreenRenderer.sun = it
                    presentation?.updateSun(it)
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.wideCameraState.collect {
                    wideCameraController.setState(it)
                    updateWideCameraTouch()
                    // The camera is read on each present, which may have stopped while paused
                    frameRenderCoordinator.requestRedraw()
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.luaWideCamera.collect {
                    wideCameraController.setScriptRequest(it)
                    frameRenderCoordinator.requestRedraw()
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                // The emulator thread is blocked while a batch builds, so the UI thread reads its progress instead, while one can build
                combine(viewModel.emulatorState, isGamePausedByOverlay) { state, isPaused ->
                    (state == EmulatorState.LoadingRom || state == EmulatorState.LoadingFirmware || state.isRunning()) && !isPaused
                }.distinctUntilChanged().collectLatest { canBuildShaders ->
                    // A game that stopped shows no build; a paused one keeps its last line until the poll reads it again on the resume
                    if (!canBuildShaders && !isGamePausedByOverlay.value) {
                        binding.textShaderBuild.isVisible = false
                    }
                    while (canBuildShaders) {
                        val shaderBuild = MelonEmulator.getShownShaderBuild()
                        binding.textShaderBuild.isVisible = shaderBuild != 0
                        if (shaderBuild != 0) {
                            binding.textShaderBuild.text = getString(R.string.info_building_shaders, shaderBuild ushr 16, shaderBuild and 0xFFFF)
                        }
                        delay(SHADER_BUILD_POLL_MS)
                    }
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.toastEvent.collectLatest {
                    val (message, duration) = when (it) {
                        ToastEvent.GbaLoadFailed -> R.string.error_load_gba_rom to Toast.LENGTH_SHORT
                        ToastEvent.QuickSaveSuccessful -> R.string.saved to Toast.LENGTH_SHORT
                        ToastEvent.QuickLoadSuccessful -> R.string.loaded to Toast.LENGTH_SHORT
                        ToastEvent.RewindNotEnabled -> R.string.rewind_not_enabled to Toast.LENGTH_SHORT
                        ToastEvent.RewindNotAvailableWhileRAHardcoreModeEnabled -> R.string.rewind_unavailable_ra_hardcore_enabled to Toast.LENGTH_LONG
                        ToastEvent.StateLoadFailed -> R.string.failed_load_state to Toast.LENGTH_SHORT
                        ToastEvent.StateSaveFailed -> R.string.failed_save_state to Toast.LENGTH_SHORT
                        ToastEvent.StateStateDoesNotExist -> R.string.cant_load_empty_slot to Toast.LENGTH_SHORT
                        ToastEvent.CannotUseSaveStatesWhenRAHardcoreIsEnabled -> R.string.save_states_unavailable_ra_hardcore_enabled to Toast.LENGTH_LONG
                        ToastEvent.CannotLoadStateWhenRunningFirmware,
                        ToastEvent.CannotSaveStateWhenRunningFirmware -> R.string.save_states_not_supported to Toast.LENGTH_LONG
                        ToastEvent.CannotSwitchRetroAchievementsMode -> R.string.retro_achievements_relaunch_to_apply_settings to Toast.LENGTH_LONG
                        ToastEvent.GbaModeNotSupported -> R.string.emulator_stop_gba_mode_unsupported to Toast.LENGTH_SHORT
                        ToastEvent.InternalError -> R.string.emulator_stop_internal_error to Toast.LENGTH_LONG
                    }

                    Toast.makeText(this@EmulatorActivity, message, duration).show()
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.CREATED) {
                viewModel.luaUiEvent.collect {
                    when (it) {
                        is LuaUiEvent.ScriptStopped -> {
                            if (it.error != null) {
                                val message = getString(R.string.lua_script_switched_off, it.scriptName, it.error)
                                Toast.makeText(this@EmulatorActivity, message, Toast.LENGTH_LONG).show()
                            }
                            applyLuaUiSettings(viewModel.luaUiOverrides.onScriptStopped(it.scriptId))
                        }
                        is LuaUiEvent.ScriptStarted -> viewModel.luaUiOverrides.onScriptStarted(it.scriptId)
                        is LuaUiEvent.SessionStarted -> {
                            // The game's own swap, shown before its scripts' first requests so that it's their baseline
                            viewModel.luaUiOverrides.onSessionStarted(mapOf(LuaUiSetting.SWAP_SCREENS to it.screensSwapped))
                            applyLuaUiSetting(LuaUiSetting.SWAP_SCREENS, it.screensSwapped)
                        }
                        is LuaUiEvent.Request -> {
                            val value = viewModel.luaUiOverrides.onScriptRequest(it.setting, it.scriptId, it.value, getLuaUiSetting(it.setting))
                            applyLuaUiSetting(it.setting, value)
                        }
                        LuaUiEvent.SessionEnded -> {
                            val values = viewModel.luaUiOverrides.onSessionEnded()
                            // Nothing to put back if the screen is closing
                            if (!isFinishing) {
                                applyLuaUiSettings(values)
                            }
                        }
                    }
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.CREATED) {
                viewModel.uiEvent.collectLatest {
                    when (it) {
                        EmulatorUiEvent.CloseEmulator -> {
                            frameRenderCoordinator.stopRendering()
                            presentation?.dismiss()
                            finish()
                        }
                        is EmulatorUiEvent.OpenScreen.CheatsScreen -> {
                            val intent = Intent(this@EmulatorActivity, CheatsActivity::class.java)
                            intent.putExtra(CheatsActivity.KEY_ROM_INFO, RomInfoParcelable.fromRomInfo(it.romInfo))
                            cheatsLauncher.launch(intent)
                        }
                        EmulatorUiEvent.OpenScreen.SettingsScreen -> {
                            val settingsIntent = Intent(this@EmulatorActivity, SettingsActivity::class.java)
                            settingsLauncher.launch(settingsIntent)
                        }
                        is EmulatorUiEvent.OpenScreen.GameSettingsScreen -> {
                            settingsLauncher.launch(RomDetailsActivity.getIntentFromGame(this@EmulatorActivity, it.rom))
                        }
                        is EmulatorUiEvent.ShowPauseMenu -> showPauseMenu(it.pauseMenu)
                        is EmulatorUiEvent.ShowRewindWindow -> showRewindWindow(it.rewindWindow, it.windowPosition)
                        EmulatorUiEvent.ShowAchievementList -> {
                            activeOverlays.addActiveOverlay(EmulatorOverlay.ACHIEVEMENTS_DIALOG)
                            showAchievementList.value = true
                        }
                        is EmulatorUiEvent.ShowLuaScripts -> showLuaScriptsDialog(it.scripts)
                        EmulatorUiEvent.ShowPendingSubmissionsDialog -> {
                            activeOverlays.addActiveOverlay(EmulatorOverlay.PENDING_SUBMISSION_CONFIRM_EXIT)
                            showPendingSubmissionsDialog.value = true
                        }
                        EmulatorUiEvent.SwapScreens -> swapScreensForPlayer()
                    }
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.rumbleEvent.collect {
                    when (it) {
                        is RumbleEvent.RumbleStart -> emulatorRumbleManager.startRumbling()
                        RumbleEvent.RumbleStop -> emulatorRumbleManager.stopRumbling()
                    }
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.CREATED) {
                viewModel.emulatorState.collectLatest {
                    // Every session change passes here: GBA to DS, DS to GBA, a game to firmware
                    updateDisplaysForSystem()
                    when (it) {
                        is EmulatorState.Uninitialized -> {
                            binding.viewLayoutControls.isInvisible = true
                            performanceOverlay.setGameRunning(false)
                            binding.textLoading.isGone = true
                        }
                        is EmulatorState.ValidatingFirmware -> {
                            showLoadingState()
                            emulatorMotionManager.stop()
                            emulatorLaunchValidatorDelegate.validateFirmware(it.consoleType)
                        }
                        is EmulatorState.ValidatingRom -> {
                            showLoadingState()
                            emulatorMotionManager.stop()
                            emulatorLaunchValidatorDelegate.validateRom(it.rom)
                        }
                        EmulatorState.LoadingFirmware,
                        EmulatorState.LoadingRom -> showLoadingState()
                        is EmulatorState.RunningRom,
                        is EmulatorState.RunningFirmware -> {
                            frontendInputHandler.resetFastForward()
                            reapplyLuaUiSettings()
                            applyScreenSettings()
                            performanceOverlay.setGameRunning(true)
                            performanceOverlay.setUsesBarAboveScreen((it as? EmulatorState.RunningRom)?.rom?.system == RomSystem.GBA)
                            binding.textLoading.isGone = true
                            binding.viewLayoutControls.isVisible = true
                            backPressedCallback.isEnabled = true
                            if (it is EmulatorState.RunningRom) {
                                startMotionManagerIfNeeded(it.rom)
                            }
                            // Also the answer "OK" to a stop question: the new session is the one that frees the screen
                            scheduleFreeScreenReport()
                            // Focus losses while loading are ignored, so start paused if focus is already gone
                            if (audioFocusManager.isFocusLost && !activeOverlays.hasActiveOverlays()) {
                                viewModel.pauseEmulator(true)
                            } else if (!lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) {
                                // The native setup clears the pause onPause() set while the game loaded, so a game that starts behind
                                // another app or a dark screen pauses here; onResume() resumes it
                                viewModel.pauseEmulator(false)
                            }
                        }
                        is EmulatorState.RomLoadError -> {
                            binding.viewLayoutControls.isInvisible = true
                            performanceOverlay.setGameRunning(false)
                            binding.textLoading.isGone = true
                            showRomLoadErrorDialog(R.string.error_load_rom_message)
                        }
                        is EmulatorState.RomFolderUnreadableError -> {
                            binding.viewLayoutControls.isInvisible = true
                            performanceOverlay.setGameRunning(false)
                            binding.textLoading.isGone = true
                            showRomLoadErrorDialog(R.string.error_rom_folder_unreadable_message)
                        }
                        is EmulatorState.FirmwareLoadError -> {
                            binding.viewLayoutControls.isInvisible = true
                            performanceOverlay.setGameRunning(false)
                            binding.textLoading.isGone = true
                            showFirmwareLoadErrorDialog(it)
                        }
                        is EmulatorState.RomNotFoundError -> {
                            binding.viewLayoutControls.isInvisible = true
                            performanceOverlay.setGameRunning(false)
                            binding.textLoading.isGone = true
                            showRomNotFoundDialog(it.romPath)
                        }
                    }
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
                WindowInfoTracker.getOrCreate(this@EmulatorActivity).windowLayoutInfo(this@EmulatorActivity).collect {
                    val folds = it.displayFeatures.mapNotNull {
                        if (it is FoldingFeature) {
                            ScreenFold(
                                orientation = if (it.orientation == FoldingFeature.Orientation.HORIZONTAL) Orientation.LANDSCAPE else Orientation.PORTRAIT,
                                type = if (it.isSeparating) ScreenFold.FoldType.SEAMLESS else ScreenFold.FoldType.GAP,
                                foldBounds = Rect(it.bounds.left, it.bounds.top, it.bounds.width(), it.bounds.height())
                            )
                        } else {
                            null
                        }
                    }
                    viewModel.setScreenFolds(folds)
                    val foldStates = it.displayFeatures.filterIsInstance<FoldingFeature>().map { feature -> feature.state.toString() }
                    performanceLogger.logStateChange("fold", foldStates.joinToString(" ").ifEmpty { "none" })
                }
            }
        }
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(Lifecycle.State.CREATED) {
                appForegroundStateObserver.onAppMovedToBackgroundEvent.collect {
                    presentation?.dismiss()
                    presentation = null
                    performanceOverlay.setPresentation(null)
                    updatePauseMenuHost()
                }
            }
        }
    }

    override fun onStart() {
        super.onStart()
        isActivityStarted = true
        updateDisplays()
        getSystemService<DisplayManager>()?.registerDisplayListener(displayListener, null)
        getSystemService<InputManager>()?.registerInputDeviceListener(connectedControllerManager, null)
        connectedControllerManager.startTrackingControllers()
        frameRenderCoordinator.addSurface(binding.surfaceMain)
        performanceLogger.logEvent("activity_start")
    }

    private fun updateDisplays() {
        val currentDisplay = ContextCompat.getDisplayOrDefault(this)
        keepsOtherScreenFree = getSessionKeepsOtherScreenFree()
        val secondaryDisplay = if (keepsOtherScreenFree) null else secondaryDisplaySelector.getSecondaryDisplay(this)
        // Mode IDs are per display (e.g. a foldable's inner and cover screens), so the 60 Hz mode must be picked again when displays change
        updateDisplayModeLock(currentDisplay)

        val displays = deviceLayoutDisplayMapper.mapDisplaysToLayoutDisplays(currentDisplay, secondaryDisplay)
        viewModel.setConnectedDisplays(displays)
        displays.mainScreenDisplay.let {
            performanceLogger.logStateChange("display", "${it.id} ${it.width}x${it.height}")
        }

        showExternalDisplay(secondaryDisplay)

        scheduleFreeScreenReport()
    }

    private fun scheduleFreeScreenReport() {
        handler.removeCallbacks(reportFreeScreen)
        handler.post(reportFreeScreen)
    }

    /** Updates the displays when the session's system changes whether the other screen stays free. */
    private fun updateDisplaysForSystem() {
        // While stopped, onStart() updates the displays; a presentation shown now would show over another app
        if (isActivityStarted && getSessionKeepsOtherScreenFree() != keepsOtherScreenFree) {
            updateDisplays()
        }
    }

    // From the intent until the state knows the game, so a GBA game from the library never shows the presentation, not even while it loads
    private fun getSessionKeepsOtherScreenFree(): Boolean {
        val (isKnown, system) = when (val state = viewModel.emulatorState.value) {
            is EmulatorState.ValidatingRom -> true to state.rom.system
            is EmulatorState.RunningRom -> true to state.rom.system
            is EmulatorState.ValidatingFirmware, EmulatorState.LoadingFirmware, is EmulatorState.RunningFirmware -> true to null
            else -> when (val launchArgs = LaunchArgs.fromIntent(intent)) {
                is LaunchArgs.RomObject -> true to launchArgs.rom.system
                is LaunchArgs.Firmware -> true to null
                else -> false to null
            }
        }
        return GbaScreenPlacement.keepsOtherScreenFree(keepsOtherScreenFree, isKnown, system)
    }

    /** Moves a GBA game that did not start on the screen the player chose there, one time per session. */
    private fun moveNewGbaSessionToItsScreen() {
        val session = viewModel.emulatorState.value as? EmulatorState.RunningRom
        if (session?.rom?.system != RomSystem.GBA) {
            return
        }
        val isResumed = lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)
        if (!GbaScreenPlacement.checksSessionScreen(session === viewModel.screenCheckedSession, isResumed, pendingLaunchIntent != null)) {
            return
        }
        viewModel.screenCheckedSession = session
        val gameDisplayId = ContextCompat.getDisplayOrDefault(this).displayId
        GbaScreenPlacement.newSessionMoveDisplayId(settingsRepository.getGbaGameScreen(), gameDisplayId, builtInPanels.getBottomPanelId())?.let { moveGame(it, isPlayerMove = false) }
    }

    /** Moves the running GBA game to the other built-in screen for this session, if there is one. */
    private fun moveGbaGameForPlayer() {
        if (!viewModel.emulatorState.value.isRunning()) {
            return
        }
        GbaScreenPlacement.otherPanelId(ContextCompat.getDisplayOrDefault(this).displayId, builtInPanels.getBottomPanelId())?.let { moveGame(it, isPlayerMove = true) }
    }

    /** Asks again until this activity is the top resumed one or the wait is over, since one request is not always enough (seen on the Duo). */
    private fun retryTakingFocus() {
        handler.removeCallbacks(takeFocusFromCompanion)
        handler.postDelayed(takeFocusFromCompanion, FOCUS_RETRY_MS)
    }

    private fun moveGame(displayId: Int, isPlayerMove: Boolean) {
        val leftDisplayId = ContextCompat.getDisplayOrDefault(this).displayId
        if (moveDisplayId != null || !builtInPanels.isOn(displayId) || !dualScreenLayoutController.moveEmulator(this, displayId)) {
            return
        }
        DebugLog.event { "The game moves to display $displayId" }
        moveDisplayId = displayId
        handler.removeCallbacks(takeFocusFromCompanion)
        val companionApp = GbaScreenPlacement.companionAppToStart(isPlayerMove, settingsRepository.getCompanionApp())
        isCompanionStarted = companionApp != null && companionApps.start(this, companionApp, leftDisplayId)
        handler.postDelayed(finishMove, MOVE_SETTLE_MS)
        handler.removeCallbacks(stopWaitingForCompanion)
        handler.postDelayed(stopWaitingForCompanion, COMPANION_START_MS)
    }

    /** Makes Android send the window its focus again: some moves to display 0 (seen on the Duo) leave the game without keys. */
    private fun askForFocusAgain() {
        DebugLog.event { "The game lost its keys in the move and asks for the focus again" }
        window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
        // Never removed from the handler, so the flag always goes again
        handler.postDelayed({ window.clearFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE) }, FOCUS_REPAIR_MS)
    }

    private fun showExternalDisplay(secondaryDisplay: Display?) {
        // A presentation that dismissed itself (its display changed or went away) is made again
        if (presentation?.display?.displayId == secondaryDisplay?.displayId && (secondaryDisplay == null || presentation?.isShowing == true)) {
            return
        }

        presentation?.dismiss()
        presentation = null
        performanceOverlay.setPresentation(null)
        updatePauseMenuHost()

        if (secondaryDisplay != null) {
            presentation = ExternalPresentation(
                context = this,
                display = secondaryDisplay,
                frameRenderCoordinator = frameRenderCoordinator,
            ).apply {
                layoutView.apply {
                    setLayoutComponentViewBuilderFactory(RuntimeLayoutComponentViewBuilderFactory())
                    setFrontendInputHandler(frontendInputHandler)
                    setSystemInputHandler(melonTouchHandler)
                    setWideCamera(wideCameraController.takeIf { it.isEnabled })
                    viewModel.runtimeLayout.value?.let {
                        updateLayout(it)
                    }

                    setLayoutComponentToggleState(LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, frontendInputHandler.fastForwardEnabled)
                    setLayoutComponentToggleState(LayoutComponent.BUTTON_MICROPHONE_TOGGLE, frontendInputHandler.microphoneEnabled)
                    setConnectedControllersState(connectedControllerManager.controllersState.value)
                }

                updateRendererConfiguration(viewModel.runtimeRendererConfiguration.value)
                updateTiltShift(viewModel.luaTiltShift.value)
                updateBloom(viewModel.luaBloom.value)
                updateDepthOfField(viewModel.luaDepthOfField.value)
                updateShade(viewModel.luaShade.value)
                updateSun(viewModel.luaSun.value)
                updateBackground(viewModel.secondaryScreenBackground.value)
                if (binding.viewLayoutControls.areScreensSwapped()) {
                    swapScreens()
                }
                if (activeOverlays.hasActiveOverlays()) {
                    setPauseOverlayVisibility(true)
                }

                setOnDismissListener { onPresentationDismissed(this) }
                show()
            }
            performanceOverlay.setPresentation(presentation)
            updatePauseMenuHost()
        }
    }

    // Ours are dropped right after dismiss(); one Android dismissed on its own (display changed or removed) is dropped here and made again
    private fun onPresentationDismissed(dismissed: ExternalPresentation) {
        if (presentation !== dismissed || isFinishing || isDestroyed) return
        presentation = null
        performanceOverlay.setPresentation(null)
        updatePauseMenuHost()
        handler.post {
            if (lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED) && !isFinishing) {
                updateDisplays()
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        // This instance passed its start on and is finishing; it must not create a view model now
        if (isForwardedAway) {
            return
        }
        handleLaunchRequest(intent)
    }

    /** A new start while this emulator is alive: asks to stop the running game, as for any second start. */
    fun handleLaunchRequest(intent: Intent) {
        val launchArgs = LaunchArgs.fromIntent(intent)
        if (launchArgs == null)
            return

        val currentState = viewModel.emulatorState.value
        if (currentState.isRunning()) {
            // If the same ROM/firmware is already running, ignore the intent; an open question is the player's older wish, so it closes as with No
            if (launchArgs.matchesRunningState(currentState)) {
                cancelStopQuestion()
                return
            }
            // One question at a time: a start while it is open replaces the start it answers
            if (pendingLaunchIntent != null) {
                pendingLaunchIntent = intent
                return
            }

            viewModel.pauseEmulator(false)

            activeOverlays.addActiveOverlay(EmulatorOverlay.SWITCH_NEW_ROM_DIALOG)
            pendingLaunchIntent = intent
            val dialog = MaterialAlertDialogBuilder(this)
                    .setTitle(getString(R.string.title_emulator_running))
                    .setMessage(getString(R.string.message_stop_emulation))
                    .setPositiveButton(R.string.ok) { _, _ ->
                        val launchIntent = pendingLaunchIntent ?: return@setPositiveButton
                        val launchIntentArgs = LaunchArgs.fromIntent(launchIntent) ?: return@setPositiveButton
                        endStopQuestion()
                        // The new game gets a task of its own, not one over our library, and starts now while Android still allows it; EmulatorStartGate holds it until onCleared()
                        val leavesBottomPanel = leavesBottomPanel(launchIntent, launchIntentArgs)
                        val taskToLeave = findTaskToLeave(launchIntent) ?: if (leavesBottomPanel) findOwnTask() else null
                        if (taskToLeave != null || leavesBottomPanel) {
                            DebugLog.event { "The new game gets a task of its own; task $taskId closes" }
                            isReplacedByNewGame = true
                            viewModel.stopGame()
                            // Before the task goes, so isFinishing is set at once and the new start is not handed back to this activity
                            finish()
                            // Null when Android does not list the task; finish() then closes it, as this activity is alone in it
                            taskToLeave?.finishAndRemoveTask()
                            startInOwnTask(launchIntent)
                            return@setPositiveButton
                        }
                        setIntent(launchIntent)
                        viewModel.relaunchWithNewArgs(launchIntentArgs)
                    }
                    .setNegativeButton(R.string.no) { _, _ ->
                        cancelStopQuestion()
                    }
                    .setOnDismissListener { closed ->
                        // Only Back or a touch outside gets here; a question ended already (OK, No, onDestroy) must not clear a newer one
                        if (closed !== stopQuestion) {
                            return@setOnDismissListener
                        }
                        endStopQuestion()
                        // The old session goes on; a library the player opened meanwhile stays
                        scheduleFreeScreenReport()
                    }
                    .setOnCancelListener { cancelled ->
                        if (cancelled === stopQuestion) {
                            viewModel.resumeEmulator()
                        }
                    }
                    .show()
            stopQuestion = dialog
        }
    }

    // Now, not in the dialog's posted listeners, so a start handled before them opens its own question
    private fun cancelStopQuestion() {
        val question = stopQuestion ?: return
        endStopQuestion()
        question.dismiss()
        viewModel.resumeEmulator()
        scheduleFreeScreenReport()
    }

    private fun endStopQuestion() {
        activeOverlays.removeActiveOverlay(EmulatorOverlay.SWITCH_NEW_ROM_DIALOG)
        pendingLaunchIntent = null
        stopQuestion = null
    }

    /** Hands this start to the emulator that is already alive and returns true, since singleTask reuses a task only on the start's display. */
    private fun handOverToLiveEmulator(): Boolean {
        val liveEmulator = dualScreenLayoutController.getLiveEmulator(except = this) ?: return false
        DebugLog.event { "Start handed to the emulator in task ${liveEmulator.taskId}" }
        // Not on our own display, where the start could reach this instance; not twice, so this can't loop
        val isOtherDisplay = ContextCompat.getDisplayOrDefault(liveEmulator).displayId != ContextCompat.getDisplayOrDefault(this).displayId
        if (isOtherDisplay && !intent.getBooleanExtra(KEY_HANDED_OVER, false) && startOnLiveEmulatorDisplay(liveEmulator)) {
            return true
        }
        liveEmulator.handleLaunchRequest(intent)
        runCatching { getSystemService<ActivityManager>()?.moveTaskToFront(liveEmulator.taskId, 0) }
        return true
    }

    /** Starts this activity's intent again on [liveEmulator]'s display, which reaches its onNewIntent() and passes on the sender's read grant. */
    private fun startOnLiveEmulatorDisplay(liveEmulator: EmulatorActivity): Boolean {
        // Only the grant flag: a sender's CLEAR_TASK would clear the live game's task
        val handOverIntent = Intent(intent).setFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION).putExtra(KEY_HANDED_OVER, true)
        val options = ActivityOptions.makeBasic().setLaunchDisplayId(ContextCompat.getDisplayOrDefault(liveEmulator).displayId).toBundle()
        return try {
            startActivity(handOverIntent, options)
            true
        } catch (e: SecurityException) {
            // No read grant to pass on, or the display refuses us; the live emulator then gets the start directly
            DebugLog.warn("EmulatorActivity", "Could not hand the start over by a start", e)
            false
        } catch (e: IllegalArgumentException) {
            DebugLog.warn("EmulatorActivity", "Could not hand the start over by a start", e)
            false
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putBoolean(STATE_KEEPS_OTHER_SCREEN_FREE, keepsOtherScreenFree)
    }

    override fun onResume() {
        super.onResume()
        // An open menu may come back to colors changed in Settings meanwhile
        pauseMenuState.value?.palette = currentPixelPalette()
        performanceLogger.logEvent("activity_resume")
        performanceOverlay.setResumed(true)
        frameRenderCoordinator.startRendering()
        emulatorMotionManager.resume()

        if (!activeOverlays.hasActiveOverlays()) {
            disableScreenTimeOut()
            audioFocusManager.requestFocus()
            viewModel.resumeEmulator()
        }
        handler.removeCallbacks(refreshAfterResume)
        handler.post(refreshAfterResume)
        viewModel.onScreenResumed()
    }

    override fun onTopResumedActivityChanged(isTopResumedActivity: Boolean) {
        super.onTopResumedActivityChanged(isTopResumedActivity)
        isTopResumed = isTopResumedActivity
        if (isCompanionStarted && moveDisplayId == null) {
            if (isTopResumedActivity) {
                isCompanionStarted = false
                handler.removeCallbacks(takeFocusFromCompanion)
            } else {
                // A companion app slower than the move; not at once, as Home also starts with this call and pauses the game right after
                retryTakingFocus()
            }
        }
        // The player can touch the app on the other screen before the check after a move, so a return to the game checks too
        if (isTopResumedActivity && keepsOtherScreenFree) {
            handler.removeCallbacks(repairLostFocus)
            handler.postDelayed(repairLostFocus, MOVE_SETTLE_MS)
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (!hasFocus) {
            // Key events stop arriving without focus, so the hold's release would be lost
            frontendInputHandler.releaseFastForwardHold()
        }
        setupFullscreen()
    }

    private fun setupFullscreen() {
        // Runs on every focus change, so a change made in the settings is picked up when returning to the game
        window.setupGameSystemBars(viewModel.isStatusBarShown())
    }

    private fun startMotionManagerIfNeeded(rom: Rom) {
        val gbaSlotConfig = rom.config.gbaSlotConfig
        if (gbaSlotConfig is RomGbaSlotConfig.MotionPakHomebrew || gbaSlotConfig is RomGbaSlotConfig.MotionPakRetail) {
            emulatorMotionManager.start()
        }
    }

    /** Sets up the window, surfaces and performance overlay from the settings. */
    private fun applyScreenSettings() {
        val settings = viewModel.getScreenSettings()
        window.setSustainedPerformanceMode(settings.isSustainedPerformanceModeEnabled)
        // Only sets the surfaces' frame rate; the emulator gets frame pacing through its configuration
        frameRenderCoordinator.setFramePacingEnabled(settings.isFramePacingEnabled)
        displayLock60HzEnabled = settings.isDisplayLock60HzEnabled
        updateDisplayModeLock(ContextCompat.getDisplayOrDefault(this))
        performanceOverlay.applySettings(settings.performanceOverlay)
    }

    /** Pins the window to the display's 60 Hz mode while the lock is on and fast-forward is off, as some devices ignore the hint. */
    private fun updateDisplayModeLock(display: Display) {
        val lockActive = displayLock60HzEnabled && !frontendInputHandler.isFastForwardActive
        val preferredModeId = if (lockActive) (display.find60HzMode()?.modeId ?: 0) else 0
        val attributes = window.attributes
        // Only update the window when the mode changes, since that triggers onDisplayChanged() and so this again
        if (attributes.preferredDisplayModeId != preferredModeId) {
            attributes.preferredDisplayModeId = preferredModeId
            window.attributes = attributes
        }
    }

    private fun setupSoftInput(layoutConfiguration: RuntimeInputLayoutConfiguration?) {
        if (layoutConfiguration != null) {
            setLayoutOrientation(layoutConfiguration.layoutOrientation)
            with(binding.viewLayoutControls) {
                instantiateLayout(layoutConfiguration, LayoutTarget.MAIN_SCREEN)
                setLayoutComponentToggleState(LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, frontendInputHandler.fastForwardEnabled)
                setLayoutComponentToggleState(LayoutComponent.BUTTON_MICROPHONE_TOGGLE, frontendInputHandler.microphoneEnabled)
            }
            handler.post {
                updateRendererScreenAreas()
            }

            presentation?.apply {
                updateLayout(layoutConfiguration)
                layoutView.setLayoutComponentToggleState(LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, frontendInputHandler.fastForwardEnabled)
                layoutView.setLayoutComponentToggleState(LayoutComponent.BUTTON_MICROPHONE_TOGGLE, frontendInputHandler.microphoneEnabled)
            }
        } else {
            binding.viewLayoutControls.destroyLayout()
            presentation?.layoutView?.destroyLayout()
        }
    }

    private fun getLuaUiSetting(setting: LuaUiSetting): Boolean {
        return when (setting) {
            LuaUiSetting.SWAP_SCREENS -> binding.viewLayoutControls.areScreensSwapped()
            LuaUiSetting.SHOW_CONTROLS -> binding.viewLayoutControls.isSoftInputVisible()
            LuaUiSetting.FAST_FORWARD -> frontendInputHandler.fastForwardEnabled
        }
    }

    /** Changes a setting for Lua scripts if it differs from the UI, without counting as the player's change. */
    private fun applyLuaUiSetting(setting: LuaUiSetting, value: Boolean) {
        if (getLuaUiSetting(setting) == value) {
            return
        }

        when (setting) {
            LuaUiSetting.SWAP_SCREENS -> swapScreensEverywhere()
            LuaUiSetting.SHOW_CONTROLS -> frontendInputHandler.toggleSoftInputVisibility()
            LuaUiSetting.FAST_FORWARD -> frontendInputHandler.setFastForwardFromScript(value)
        }
    }

    /** Puts back the swap and controls values the scripts hold after the activity is recreated. */
    private fun reapplyLuaUiSettings() {
        listOf(LuaUiSetting.SWAP_SCREENS, LuaUiSetting.SHOW_CONTROLS).forEach { setting ->
            viewModel.luaUiOverrides.getScriptValue(setting)?.let { applyLuaUiSetting(setting, it) }
        }
    }

    private fun applyLuaUiSettings(values: Map<LuaUiSetting, Boolean>) {
        values.forEach { (setting, value) -> applyLuaUiSetting(setting, value) }
    }

    /** The player swapped the screens, so no script holds the swap anymore. */
    private fun swapScreensForPlayer() {
        // A GBA game has one screen, so the game itself goes to the other one
        if (viewModel.isGbaSession()) {
            moveGbaGameForPlayer()
            return
        }
        viewModel.luaUiOverrides.onPlayerChanged(LuaUiSetting.SWAP_SCREENS)
        swapScreensEverywhere()
        viewModel.onPlayerSwappedScreens(binding.viewLayoutControls.areScreensSwapped())
    }

    private fun swapScreensEverywhere() {
        binding.viewLayoutControls.swapScreens()
        presentation?.swapScreens()
        viewModel.areScreensSwapped = binding.viewLayoutControls.areScreensSwapped()

        updateRendererScreenAreas()
        // Swapping moves no views, so no layout pass would move the overlay to its screen's new place
        performanceOverlay.updatePlacement()
    }

    /** Gives the layouts' DS top screen to the camera's drags and pinches while the camera is on. */
    private fun updateWideCameraTouch() {
        val camera = wideCameraController.takeIf { it.isEnabled }
        binding.viewLayoutControls.setWideCamera(camera)
        presentation?.layoutView?.setWideCamera(camera)
    }

    private fun updateRendererScreenAreas() {
        wideCameraController.setScreensSwapped(binding.viewLayoutControls.areScreensSwapped())
        val touchScreenArea = binding.viewLayoutControls.applyScreenAreasTo(mainScreenRenderer)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            window?.systemGestureExclusionRects = touchScreenArea
        }
    }

    private fun setupInputHandling(controllerConfiguration: ControllerConfiguration) {
        nativeInputListener = InputProcessor(controllerConfiguration, melonTouchHandler, frontendInputHandler)
        isRightStickFreeForCamera = listOf(MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ).all { axis ->
            InputConfig.Assignment.Axis.Direction.entries.all { controllerConfiguration.axisToInput(axis, it) == null }
        }
    }

    private fun handleBackPressed() {
        val pauseMenu = pauseMenuState.value
        if (pauseMenu == null) {
            viewModel.pauseEmulator(true)
        } else if (!pauseMenu.back()) {
            pauseMenuActions.onResume()
        }
    }

    private fun showPauseMenu(pauseMenu: PauseMenu) {
        // Ignore repeated requests (e.g. a quick double tap on the menu button) while the menu is already open
        if (pauseMenuState.value != null) {
            return
        }

        activeOverlays.addActiveOverlay(EmulatorOverlay.PAUSE_MENU)
        // Posted, as the on-screen Pause button opens the menu mid-dispatch, before the touch targets are set
        handler.post(cancelTouchesUnderPauseMenu)
        pauseMenuState.value = PixelPauseMenuState(pauseMenu, currentPixelPalette())
        updatePauseMenuHost()
    }

    private fun currentPixelPalette() = settingsRepository.getPixelPalette().toPixelPalette(this)

    /** Shows the open pause menu full screen on the presentation's display when there is one, so it covers the lower screen, and on this window otherwise. */
    private fun updatePauseMenuHost() {
        val pauseMenu = pauseMenuState.value
        val hostPresentation = presentation?.takeIf { pauseMenu != null && it.isShowing }
        isPauseMenuOnPresentation.value = hostPresentation != null
        presentation?.setMenuContent(
            if (hostPresentation != null && pauseMenu != null) {
                { key(pauseMenu) { PixelPauseMenu(pauseMenu, pauseMenuActions) } }
            } else {
                null
            },
        )
    }

    /** Closes the pause menu after [action], once: a second tap that lands before the menu is gone does nothing. */
    private fun runFromPauseMenu(action: () -> Unit) {
        if (pauseMenuState.value == null) {
            return
        }

        action()
        handler.removeCallbacks(cancelTouchesUnderPauseMenu)
        pauseMenuState.value = null
        updatePauseMenuHost()
        activeOverlays.removeActiveOverlay(EmulatorOverlay.PAUSE_MENU)
    }

    private fun disableScreenTimeOut() {
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }

    private fun enableScreenTimeOut() {
        window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        // The menu may be on the presentation, whose window never takes key focus, so its keys come from here wherever it is
        if (pauseMenuState.value?.handleKey(event, pauseMenuActions.onResume) == true)
            return true

        if (!activeOverlays.hasActiveOverlays() && nativeInputListener.onKeyEvent(event))
            return true

        return super.dispatchKeyEvent(event)
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        // Lua scripts can read the sticks, so send them while one runs
        if (event.isFromSource(InputDevice.SOURCE_CLASS_JOYSTICK) && viewModel.areLuaScriptsRunning()) {
            MelonEmulator.updateLuaSticks(
                event.getAxisValue(MotionEvent.AXIS_X),
                event.getAxisValue(MotionEvent.AXIS_Y),
                event.getAxisValue(MotionEvent.AXIS_Z),
                event.getAxisValue(MotionEvent.AXIS_RZ),
            )
        }

        // The camera's sticks, not while a menu or dialog is over the game
        if (event.isFromSource(InputDevice.SOURCE_CLASS_JOYSTICK) && wideCameraController.isEnabled && !activeOverlays.hasActiveOverlays()) {
            if (isRightStickFreeForCamera) {
                cameraStickReader.readRight(event)
            }
            val rightX = if (isRightStickFreeForCamera) cameraStickReader.rightX else 0f
            val rightY = if (isRightStickFreeForCamera) cameraStickReader.rightY else 0f
            val isLeftStickPushed = maxOf(abs(event.getAxisValue(MotionEvent.AXIS_X)), abs(event.getAxisValue(MotionEvent.AXIS_Y))) > LEFT_STICK_MOVE_THRESHOLD
            wideCameraController.onSticks(rightX, rightY, isLeftStickPushed)
        }

        if (!activeOverlays.hasActiveOverlays() && nativeInputListener.onMotionEvent(event))
            return true

        return super.dispatchGenericMotionEvent(event)
    }

    private fun showLuaScriptsDialog(scripts: List<LuaScriptStatus>) {
        activeOverlays.addActiveOverlay(EmulatorOverlay.LUA_SCRIPTS_DIALOG)
        luaScriptsDialogState.value = scripts
    }

    private fun closeLuaScriptsDialog() {
        luaScriptsDialogState.value = null
        activeOverlays.removeActiveOverlay(EmulatorOverlay.LUA_SCRIPTS_DIALOG)
        viewModel.resumeEmulator()
    }

    private fun openLuaScriptOptionsDialog(scriptId: Int, script: LuaScriptStatus) {
        // Added before the scripts dialog goes, so the emulator stays paused in between
        activeOverlays.addActiveOverlay(EmulatorOverlay.LUA_SCRIPT_OPTIONS_DIALOG)
        luaScriptOptionsDialogState.value = LuaScriptOptionsDialogState(scriptId, script.name, script.options, script.optionValues)
        // Closed without resuming the emulator
        luaScriptsDialogState.value = null
        activeOverlays.removeActiveOverlay(EmulatorOverlay.LUA_SCRIPTS_DIALOG)
    }

    private fun closeLuaScriptOptionsDialog() {
        luaScriptOptionsDialogState.value = null
        activeOverlays.removeActiveOverlay(EmulatorOverlay.LUA_SCRIPT_OPTIONS_DIALOG)
        viewModel.resumeEmulator()
    }

    private fun showRomLoadErrorDialog(@StringRes message: Int) {
        activeOverlays.addActiveOverlay(EmulatorOverlay.ROM_LOAD_ERROR_DIALOG)
        MaterialAlertDialogBuilder(this)
            .setCancelable(false)
            .setTitle(R.string.error_load_rom)
            .setMessage(message)
            .setPositiveButton(R.string.ok) { dialog, _ ->
                dialog.dismiss()
                finish()
            }
            .show()
    }

    private fun showRomNotFoundDialog(romPath: String) {
        activeOverlays.addActiveOverlay(EmulatorOverlay.ROM_NOT_FOUND_DIALOG)
        MaterialAlertDialogBuilder(this)
            .setTitle(R.string.error_rom_not_found)
            .setMessage(getString(R.string.error_rom_not_found_info, romPath))
            .setPositiveButton(R.string.ok) { _, _ ->
                finish()
            }
            .setOnDismissListener {
                finish()
            }
            .show()
    }

    private fun showFirmwareLoadErrorDialog(error: EmulatorState.FirmwareLoadError) {
        activeOverlays.addActiveOverlay(EmulatorOverlay.FIRMWARE_LOAD_ERROR_DIALOG)
        MaterialAlertDialogBuilder(this)
            .setCancelable(false)
            .setTitle(R.string.error_load_firmware)
            .setMessage(resources.getString(R.string.error_load_firmware_message, error.reason.toString()))
            .setPositiveButton(R.string.ok) { dialog, _ ->
                dialog.dismiss()
                finish()
            }
            .show()
    }

    private fun showRewindWindow(rewindWindow: RewindWindow, windowPosition: RewindWindowPosition) {
        activeOverlays.addActiveOverlay(EmulatorOverlay.REWIND_WINDOW)
        rewindWindowState.value = RewindWindowState.Visible(rewindWindow, windowPosition)
    }

    private fun closeRewindWindow() {
        activeOverlays.removeActiveOverlay(EmulatorOverlay.REWIND_WINDOW)
        rewindWindowState.value = RewindWindowState.Hidden
        viewModel.resumeEmulator()
    }

    private fun showLoadingState() {
        binding.viewLayoutControls.isInvisible = true
        performanceOverlay.setGameRunning(false)
        binding.textLoading.isVisible = true
    }

    private fun updateOrientation(configuration: Configuration) {
        val orientation = if (configuration.orientation == Configuration.ORIENTATION_PORTRAIT) {
            Orientation.PORTRAIT
        } else {
            Orientation.LANDSCAPE
        }
        viewModel.setSystemOrientation(orientation)
    }

    override fun onPause() {
        super.onPause()
        performanceLogger.logEvent("activity_pause")
        performanceOverlay.setResumed(false)
        frontendInputHandler.releaseFastForwardHold()
        enableScreenTimeOut()
        frameRenderCoordinator.stopRendering()
        emulatorMotionManager.pause()
        viewModel.pauseEmulator(false)
        viewModel.onScreenPaused()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        if (isForwardedAway) {
            return
        }
        updateOrientation(newConfig)
        // After a display move the app still reports the old display; one frame of delay fixes it
        handler.post {
            updateDisplays()
        }
    }

    override fun onStop() {
        super.onStop()
        isActivityStarted = false
        // A game left with Home on the upper panel would cover the menus on the lower one; onStart() recreates the presentation
        if (settingsRepository.isDualScreenLayoutEnabled()) {
            presentation?.dismiss()
            presentation = null
            performanceOverlay.setPresentation(null)
            updatePauseMenuHost()
        }
        getSystemService<DisplayManager>()?.unregisterDisplayListener(displayListener)
        getSystemService<InputManager>()?.unregisterInputDeviceListener(connectedControllerManager)
        connectedControllerManager.stopTrackingControllers()
        frameRenderCoordinator.removeSurface(binding.surfaceMain)
        performanceLogger.logEvent("activity_stop")
    }

    override fun onDestroy() {
        super.onDestroy()
        if (isForwardedAway) {
            return
        }
        handler.removeCallbacks(cancelTouchesUnderPauseMenu)
        handler.removeCallbacks(reportFreeScreen)
        handler.removeCallbacks(refreshAfterResume)
        handler.removeCallbacks(finishMove)
        handler.removeCallbacks(repairLostFocus)
        handler.removeCallbacks(takeFocusFromCompanion)
        handler.removeCallbacks(stopWaitingForCompanion)
        audioFocusManager.abandonFocus()
        emulatorMotionManager.stop()
        frameRenderCoordinator.stop()
        presentation?.dismiss()
        // Its listeners then ignore it, so nothing resumes or reports on a destroyed activity
        val question = stopQuestion
        stopQuestion = null
        pendingLaunchIntent = null
        question?.dismiss()
        performanceOverlay.release()
    }

    /** This activity's task when [launchIntent] must run in a task of its own instead, else null; also null when Android does not list it. */
    private fun findTaskToLeave(launchIntent: Intent): ActivityManager.AppTask? {
        val ownTask = findOwnTask() ?: return null
        // The base intent, not the root activity: the launcher icon matches a task by it, and it stays the library's after the library is gone
        val baseComponent = runCatching { ownTask.taskInfo?.baseIntent?.component }.getOrNull() ?: return null
        val leaves = GameTaskPlacement.startsInOwnTask(
            hasSecondScreen = secondaryDisplaySelector.getSecondScreen(this) != null,
            isEmulatorTaskBase = baseComponent.className == EmulatorActivity::class.java.name,
            isFromOurUi = launchIntent.getBooleanExtra(KEY_FROM_OUR_UI, false),
            isRestartInOwnTask = launchIntent.getBooleanExtra(KEY_OWN_TASK_RESTART, false),
            canPassOnRead = canPassOnRead(launchIntent),
        )
        return ownTask.takeIf { leaves }
    }

    /** Whether [launchIntent] replaces a GBA game on the bottom screen with a game that needs both; a ROM of unknown system counts as one. */
    private fun leavesBottomPanel(launchIntent: Intent, launchArgs: LaunchArgs): Boolean {
        return GbaScreenPlacement.replacementLeavesBottomPanel(
            replacesGbaGame = keepsOtherScreenFree,
            isGbaStart = (launchArgs as? LaunchArgs.RomObject)?.rom?.system == RomSystem.GBA,
            gameDisplayId = ContextCompat.getDisplayOrDefault(this).displayId,
            bottomPanelId = builtInPanels.getBottomPanelId(),
        ) && canPassOnRead(launchIntent)
    }

    private fun findOwnTask(): ActivityManager.AppTask? {
        val ownTaskId = taskId
        return getSystemService<ActivityManager>()?.appTasks?.firstOrNull { runCatching { it.taskInfo?.taskId }.getOrNull() == ownTaskId }
    }

    /** Whether this app can grant read access to [launchIntent]'s URI, as the start in a task of its own must; a URI in an extra needs no grant. */
    private fun canPassOnRead(launchIntent: Intent): Boolean {
        val uri = launchIntent.data ?: return true
        return checkCallingOrSelfUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION) == PackageManager.PERMISSION_GRANTED
    }

    /** Starts [launchIntent] in a new task, right after this activity's task was removed. */
    private fun startInOwnTask(launchIntent: Intent) {
        // Only these flags: the sender's flags are not ours to repeat, and the grant passes on the read access this activity got
        val ownTaskIntent = Intent(launchIntent)
            .setFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_GRANT_READ_URI_PERMISSION)
            .putExtra(KEY_OWN_TASK_RESTART, true)
        // Display 0 on built-in panels, as from our UI, since right after a task move this activity can still report the display the task left
        val options = defaultDisplayLaunchOptions(this, deviceLayoutDisplayMapper)
            ?: ActivityOptions.makeBasic().setLaunchDisplayId(ContextCompat.getDisplayOrDefault(this).displayId).toBundle()
        try {
            startActivity(ownTaskIntent, options)
        } catch (e: SecurityException) {
            // The read grant was checked before, so the display refused us; Android then picks the display
            DebugLog.warn("EmulatorActivity", "Could not start the game on its display", e)
            startInOwnTaskOnAnyDisplay(ownTaskIntent)
        } catch (e: IllegalArgumentException) {
            // The display went away in the meantime
            DebugLog.warn("EmulatorActivity", "Could not start the game on its display", e)
            startInOwnTaskOnAnyDisplay(ownTaskIntent)
        }
    }

    private fun startInOwnTaskOnAnyDisplay(ownTaskIntent: Intent) {
        // The old task and game are gone already, so a failure here can only be logged
        runCatching { startActivity(ownTaskIntent) }.onFailure { Log.e("EmulatorActivity", "Could not start the game in a task of its own", it) }
    }
}