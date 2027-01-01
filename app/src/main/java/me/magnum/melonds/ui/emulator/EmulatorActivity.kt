package me.magnum.melonds.ui.emulator

import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.hardware.display.DisplayManager
import android.hardware.input.InputManager
import android.media.AudioManager
import android.net.Uri
import android.os.Bundle
import android.os.Handler
import android.view.Display
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.View
import android.view.Window
import android.view.WindowManager
import android.widget.Toast
import androidx.activity.OnBackPressedCallback
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.annotation.StringRes
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.isInvisible
import androidx.core.view.isVisible
import androidx.documentfile.provider.DocumentFile
import androidx.lifecycle.DEFAULT_ARGS_KEY
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.lifecycle.viewmodel.MutableCreationExtras
import androidx.lifecycle.withResumed
import androidx.window.layout.FoldingFeature
import androidx.window.layout.WindowInfoTracker
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import dagger.hilt.android.AndroidEntryPoint
import kotlin.math.abs
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.R
import me.magnum.melonds.common.DirectoryAccessValidator
import me.magnum.melonds.common.Permission
import me.magnum.melonds.common.PermissionHandler
import me.magnum.melonds.common.UriPermissionManager
import me.magnum.melonds.common.contracts.DirectoryPickerContract
import me.magnum.melonds.databinding.ActivityEmulatorBinding
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.InputConfig
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenFold
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomGbaSlotConfig
import me.magnum.melonds.domain.model.ui.Orientation
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.extensions.find60HzMode
import me.magnum.melonds.extensions.setLayoutOrientation
import me.magnum.melonds.extensions.setupGameSystemBars
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LaunchStepLog
import me.magnum.melonds.impl.diagnostics.PerformanceLogger
import me.magnum.melonds.impl.emulator.LifecycleOwnerProvider
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.impl.roms.RomIconProvider
import me.magnum.melonds.impl.system.AppForegroundStateObserver
import me.magnum.melonds.impl.system.CompanionApps
import me.magnum.melonds.ui.common.DualScreenLayoutController
import me.magnum.melonds.parcelables.RomInfoParcelable
import me.magnum.melonds.parcelables.RomParcelable
import me.magnum.melonds.ui.cheats.CheatsActivity
import me.magnum.melonds.ui.common.rom.EmulatorLaunchValidatorDelegate
import me.magnum.melonds.ui.emulator.component.EmulatorAudioFocusManager
import me.magnum.melonds.ui.emulator.component.EmulatorOverlayTracker
import me.magnum.melonds.ui.emulator.cover.CoverMascotSession
import me.magnum.melonds.ui.emulator.cover.CoverRequestLimiter
import me.magnum.melonds.ui.emulator.gbamascot.GbaMascotHost
import me.magnum.melonds.ui.emulator.gbamascot.GbaMascotStage
import me.magnum.melonds.ui.emulator.input.ConnectedControllerManager
import me.magnum.melonds.ui.emulator.input.EmulatorMotionManager
import me.magnum.melonds.ui.emulator.input.EmulatorRumbleManager
import me.magnum.melonds.ui.emulator.input.EmulatorFrontendInput
import me.magnum.melonds.ui.emulator.camera.WideCameraController
import me.magnum.melonds.ui.emulator.camera.CameraStickReader
import me.magnum.melonds.ui.emulator.input.InputProcessor
import me.magnum.melonds.ui.emulator.launch.GameTaskStarter
import me.magnum.melonds.ui.emulator.launch.LaunchCardHost
import me.magnum.melonds.ui.emulator.launch.StopQuestion
import me.magnum.melonds.ui.emulator.mascot.RindMood
import me.magnum.melonds.ui.emulator.mascot.rindMoodFlow
import me.magnum.melonds.ui.emulator.input.MelonTouchHandler
import me.magnum.melonds.ui.emulator.model.EmulatorOverlay
import me.magnum.melonds.ui.emulator.model.EmulatorState
import me.magnum.melonds.ui.emulator.model.EmulatorUiEvent
import me.magnum.melonds.ui.emulator.model.LaunchArgs
import me.magnum.melonds.ui.emulator.model.RumbleEvent
import me.magnum.melonds.ui.emulator.model.RuntimeInputLayoutConfiguration
import me.magnum.melonds.ui.emulator.model.LuaUiEvent
import me.magnum.melonds.ui.emulator.model.LuaUiSetting
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlayController
import me.magnum.melonds.ui.emulator.pause.PauseMenuHost
import me.magnum.melonds.ui.emulator.render.EmulatorDisplays
import me.magnum.melonds.ui.emulator.render.FrameRenderCoordinator
import me.magnum.melonds.ui.emulator.ui.EmulatorOverlays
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
        private const val STATE_KEEPS_OTHER_SCREEN_FREE = "keeps_other_screen_free"
        // How far the left stick has to be pushed to count as the player moving, for the WideMelon camera's return to center
        private const val LEFT_STICK_MOVE_THRESHOLD = 0.3f
        // How often the shader build message reads the native progress while the screen is shown
        private const val SHADER_BUILD_POLL_MS = 250L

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
    lateinit var coverRequestLimiter: CoverRequestLimiter

    @Inject
    lateinit var deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper

    @Inject
    lateinit var builtInPanels: BuiltInPanels

    @Inject
    lateinit var companionApps: CompanionApps

    @Inject
    lateinit var gbaMascotStage: GbaMascotStage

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
    lateinit var romIconProvider: RomIconProvider

    @Inject
    lateinit var dualScreenLayoutController: DualScreenLayoutController

    @Inject
    lateinit var uriPermissionManager: UriPermissionManager

    @Inject
    lateinit var directoryAccessValidator: DirectoryAccessValidator

    private lateinit var gameTaskStarter: GameTaskStarter
    private lateinit var stopQuestion: StopQuestion
    private lateinit var gbaScreenMover: GbaScreenMover
    // Set when onCreate() passed its start on (to the emulator that is already alive, or to a task of its own) and finished at once, before the views exist
    private var isForwardedAway = false
    /** True when a game in a task of its own replaces this one, so DualScreenLayoutController does not treat the finish as a game exit. */
    var isReplacedByNewGame = false
        private set
    /** True while a GBA game runs: no presentation, and DualScreenLayoutController keeps our other screens off the other display. */
    var keepsOtherScreenFree = false
        private set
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
    private val connectedControllerManager = ConnectedControllerManager()
    private lateinit var emulatorLaunchValidatorDelegate: EmulatorLaunchValidatorDelegate
    private lateinit var emulatorRumbleManager: EmulatorRumbleManager
    private lateinit var emulatorMotionManager: EmulatorMotionManager
    private lateinit var audioFocusManager: EmulatorAudioFocusManager
    private lateinit var frameRenderCoordinator: FrameRenderCoordinator
    private lateinit var mainScreenRenderer: DSRenderer
    private lateinit var melonTouchHandler: MelonTouchHandler
    private lateinit var nativeInputListener: InputProcessor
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
        // Straight from the render thread, as every core frame later is a frame more the picture trails the camera
        onGbaAreaNeeded = { MelonEmulator.setGbaWideView(true, it.side, it.rows, it.offsetX, it.offsetY) },
        lookLimits = { MelonEmulator.getLookLimits() },
        // The same for a DS game
        onLookBandNeeded = { MelonEmulator.setLookBand(it.left, it.right, it.top, it.bottom) },
    )
    // Whether the right stick is free to pan the camera, which it isn't while it's mapped to an input
    private var isRightStickFreeForCamera = true
    private val cameraStickReader = CameraStickReader()
    private lateinit var frontendInputHandler: EmulatorFrontendInput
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
    private val romFolderLauncher = registerForActivityResult(DirectoryPickerContract(Permission.READ_WRITE)) { uri ->
        val lostRomFolder = viewModel.lostRomFolder
        when {
            // Without a known folder there is nothing to check the picked one against
            uri == null || lostRomFolder == null -> finishOnceResumed()
            // The folder setting can name another folder than the game's, and a change of it drops the games that the picked one doesn't hold
            uri != lostRomFolder -> showRomLoadErrorDialog(R.string.error_rom_folder_different_message)
            persistRomFolderAccess(uri) -> finishOnceResumed()
            else -> showInvalidRomFolderDialog()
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
            pauseMenuHost.handleBackPressed()
        }
    }

    private lateinit var overlays: EmulatorOverlays
    private lateinit var pauseMenuHost: PauseMenuHost
    private lateinit var launchCardHost: LaunchCardHost
    private lateinit var emulatorDisplays: EmulatorDisplays
    // Whether an overlay is open, which keeps the game paused
    private val isGamePausedByOverlay = MutableStateFlow(false)
    private val isFastForwarding = MutableStateFlow(false)
    private var coverMascotSession: CoverMascotSession? = null
    private var gbaMascotHost: GbaMascotHost? = null
    private val activeOverlays = EmulatorOverlayTracker(
        onOverlaysCleared = {
            frameRenderCoordinator.setPausedByOverlay(false)
            isGamePausedByOverlay.value = false
            disableScreenTimeOut()
            performanceOverlay.setMenusOpen(false)
            binding.viewLayoutControls.areControlsKeptFromBackGesture = true
            emulatorDisplays.presentation?.setPauseOverlayVisibility(false)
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
            // The controls are under the menu now, where a back swipe closes it
            binding.viewLayoutControls.areControlsKeptFromBackGesture = false
            emulatorDisplays.presentation?.setPauseOverlayVisibility(true)
            performanceOverlay.setMenusOpen(true)
            frameRenderCoordinator.setPausedByOverlay(true)
            launchCardHost.onGamePaused()
            isGamePausedByOverlay.value = true
        }
    )

    override fun onCreate(savedInstanceState: Bundle?) {
        LaunchStepLog.mark("activity onCreate start")
        super.onCreate(savedInstanceState)
        gameTaskStarter = GameTaskStarter(this, dualScreenLayoutController, secondaryDisplaySelector, deviceLayoutDisplayMapper, builtInPanels)
        // Before the view model exists, so this instance loads nothing
        if (savedInstanceState == null && gameTaskStarter.handOverToLiveEmulator()) {
            isForwardedAway = true
            finish()
            return
        }
        // Before the view model exists, so nothing has loaded
        val taskToLeave = if (savedInstanceState == null) gameTaskStarter.findTaskToLeave(intent) else null
        if (taskToLeave != null) {
            DebugLog.event { "The game gets a task of its own; task $taskId closes" }
            isForwardedAway = true
            finish()
            taskToLeave.finishAndRemoveTask()
            gameTaskStarter.startInOwnTask(intent)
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
        frontendInputHandler = EmulatorFrontendInput(
            viewModel = viewModel,
            layoutView = binding.viewLayoutControls,
            presentation = { emulatorDisplays.presentation },
            frameRenderCoordinator = frameRenderCoordinator,
            wideCameraController = wideCameraController,
            swapScreens = ::swapScreensForPlayer,
            onFastForwardChanged = {
                isFastForwarding.value = frontendInputHandler.isFastForwardActive
                updateDisplayModeLock(ContextCompat.getDisplayOrDefault(this))
            },
        )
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
            setFrameLayoutProvider { mainScreenRenderer.frameLayout }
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
                emulatorDisplays.updateRendererScreenAreas()
                viewModel.setUiSize(newWidth, newHeight)
            }
        }
        binding.viewLayoutControls.addOnLayoutChangeListener(layoutChangeListener)

        updateOrientation(resources.configuration)
        disableScreenTimeOut()

        pauseMenuHost = PauseMenuHost(
            activity = this,
            handler = handler,
            viewModel = viewModel,
            activeOverlays = activeOverlays,
            settingsRepository = settingsRepository,
            rootView = binding.root,
            mainLayoutView = binding.viewLayoutControls,
            mainSurfaceView = binding.surfaceMain,
            presentation = { emulatorDisplays.presentation },
            performanceOverlay = performanceOverlay,
        )
        emulatorDisplays = EmulatorDisplays(
            activity = this,
            handler = handler,
            viewModel = viewModel,
            frameRenderCoordinator = frameRenderCoordinator,
            frontendInputHandler = frontendInputHandler,
            melonTouchHandler = melonTouchHandler,
            wideCameraController = wideCameraController,
            connectedControllerManager = connectedControllerManager,
            mainLayoutView = binding.viewLayoutControls,
            mainScreenRenderer = mainScreenRenderer,
            activeOverlays = activeOverlays,
            performanceOverlay = performanceOverlay,
            pauseMenuHost = pauseMenuHost,
            updateDisplays = ::updateDisplays,
        )
        launchCardHost = LaunchCardHost(
            activity = this,
            handler = handler,
            settingsRepository = settingsRepository,
            romIconProvider = romIconProvider,
            frameRenderCoordinator = frameRenderCoordinator,
            mainLayoutView = binding.viewLayoutControls,
            mainSurfaceView = binding.surfaceMain,
            presentation = { emulatorDisplays.presentation },
            expectedLayout = emulatorViewModel.expectedLayout,
            controllersState = connectedControllerManager.controllersState,
            onLaunchShown = { emulatorViewModel.onLaunchShown() },
            // The first frame can wait for a shader build, whose text then has to show over the card
            onCardShownChanged = { isShown -> binding.textShaderBuild.translationZ = if (isShown) 1f else 0f },
        )
        // After the displays, which opening an overlay changes
        pauseMenuHost.restorePauseMenu()
        overlays = EmulatorOverlays(viewModel, activeOverlays, ::returnToSession)
        stopQuestion = StopQuestion(this, viewModel, activeOverlays, pauseMenuHost::coverPauseMenu, ::returnToSession, { gbaScreenMover.scheduleFreeScreenReport() }, ::switchToNewGame)
        val rindMoods = createRindMoodFlow()
        val mascotHost = GbaMascotHost(this, viewModel, settingsRepository, builtInPanels, dualScreenLayoutController, gbaMascotStage, rindMoods)
        gbaMascotHost = mascotHost
        gbaScreenMover = GbaScreenMover(this, handler, viewModel, settingsRepository, builtInPanels, companionApps, dualScreenLayoutController, stopQuestion, mascotHost, gbaMascotStage) { isActivityStarted }
        binding.layoutCompose.setContent {
            MelonTheme {
                val achievementsViewModel = viewModels<EmulatorRetroAchievementsViewModel>().value
                launchCardHost.Content()
                overlays.Content(achievementsViewModel) {
                    pauseMenuHost.Content()
                }
            }
        }

        collectWhile(Lifecycle.State.STARTED, permissionHandler.observePermissionRequests()) {
            permissionRequestLauncher.launch(arrayOf(it))
        }

        collectWhile(Lifecycle.State.STARTED, viewModel.expectedLayout.filterNotNull()) {
            binding.viewLayoutControls.expectSoftInputBehaviour(it.softInputBehaviour)
        }
        collectLatestWhile(Lifecycle.State.STARTED, viewModel.runtimeLayout) {
            setupSoftInput(it)
        }
        collectWhile(Lifecycle.State.STARTED, viewModel.controllerConfiguration) {
            setupInputHandling(it)
            connectedControllerManager.setCurrentControllerConfiguration(it)
        }
        collectWhile(Lifecycle.State.STARTED, connectedControllerManager.controllersState) {
            binding.viewLayoutControls.setConnectedControllersState(it)
            emulatorDisplays.presentation?.layoutView?.setConnectedControllersState(it)
        }
        collectLatestWhile(Lifecycle.State.STARTED, viewModel.mainScreenBackground) {
            mainScreenRenderer.setBackground(it)
        }
        collectLatestWhile(Lifecycle.State.STARTED, viewModel.secondaryScreenBackground) {
            emulatorDisplays.presentation?.updateBackground(it)
        }
        collectLatestWhile(Lifecycle.State.STARTED, viewModel.runtimeRendererConfiguration) {
            mainScreenRenderer.updateRendererConfiguration(it)
            emulatorDisplays.presentation?.updateRendererConfiguration(it)
        }
        collectWhile(Lifecycle.State.STARTED, viewModel.luaTiltShift) {
            mainScreenRenderer.tiltShift = it
            emulatorDisplays.presentation?.updateTiltShift(it)
        }
        collectWhile(Lifecycle.State.STARTED, viewModel.luaBloom) {
            mainScreenRenderer.bloom = it
            emulatorDisplays.presentation?.updateBloom(it)
        }
        collectWhile(Lifecycle.State.STARTED, viewModel.luaDepthOfField) {
            mainScreenRenderer.depthOfField = it
            emulatorDisplays.presentation?.updateDepthOfField(it)
        }
        collectWhile(Lifecycle.State.STARTED, viewModel.luaShade) {
            mainScreenRenderer.shade = it
            emulatorDisplays.presentation?.updateShade(it)
        }
        collectWhile(Lifecycle.State.STARTED, viewModel.luaSun) {
            mainScreenRenderer.sun = it
            emulatorDisplays.presentation?.updateSun(it)
        }
        collectWhile(Lifecycle.State.STARTED, viewModel.wideCameraState) {
            wideCameraController.setState(it)
            updateWideCameraTouch()
            // The camera is read on each present, which may have stopped while paused
            frameRenderCoordinator.requestRedraw()
        }
        collectWhile(Lifecycle.State.STARTED, viewModel.luaWideCamera) {
            wideCameraController.setScriptRequest(it)
            frameRenderCoordinator.requestRedraw()
        }
        // The emulator thread is blocked while a batch builds, so the UI thread reads its progress instead, while one can build
        val canBuildShadersFlow = combine(viewModel.emulatorState, isGamePausedByOverlay) { state, isPaused ->
            (state == EmulatorState.LoadingRom || state == EmulatorState.LoadingFirmware || state.isRunning()) && !isPaused
        }.distinctUntilChanged()
        collectLatestWhile(Lifecycle.State.STARTED, canBuildShadersFlow) { canBuildShaders ->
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
        collectLatestWhile(Lifecycle.State.STARTED, viewModel.toastEvent) {
            Toast.makeText(this@EmulatorActivity, it.message, it.duration).show()
        }
        collectWhile(Lifecycle.State.CREATED, viewModel.luaUiEvent) {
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
        collectLatestWhile(Lifecycle.State.CREATED, viewModel.uiEvent) {
            when (it) {
                EmulatorUiEvent.CloseEmulator -> {
                    frameRenderCoordinator.stopRendering()
                    emulatorDisplays.presentation?.dismiss()
                    finish()
                }
                is EmulatorUiEvent.OpenScreen.CheatsScreen -> {
                    val intent = Intent(this@EmulatorActivity, CheatsActivity::class.java)
                    intent.putExtra(CheatsActivity.KEY_ROM_INFO, RomInfoParcelable.fromRomInfo(it.romInfo))
                    pauseMenuHost.openScreen { cheatsLauncher.launch(intent) }
                }
                EmulatorUiEvent.OpenScreen.SettingsScreen -> {
                    val settingsIntent = Intent(this@EmulatorActivity, SettingsActivity::class.java)
                    pauseMenuHost.openScreen { settingsLauncher.launch(settingsIntent) }
                }
                is EmulatorUiEvent.OpenScreen.GameSettingsScreen -> {
                    pauseMenuHost.openScreen { settingsLauncher.launch(RomDetailsActivity.getIntentFromGame(this@EmulatorActivity, it.rom)) }
                }
                is EmulatorUiEvent.ShowPauseMenu -> pauseMenuHost.showPauseMenu(it.pauseMenu)
                EmulatorUiEvent.ReturnToPauseMenu -> pauseMenuHost.returnToPauseMenu()
                is EmulatorUiEvent.ShowRewindWindow -> overlays.showRewindWindow(it.rewindWindow, it.windowPosition)
                EmulatorUiEvent.ShowAchievementList -> {
                    pauseMenuHost.coverPauseMenu()
                    overlays.showAchievementList()
                }
                is EmulatorUiEvent.ShowLuaScripts -> {
                    pauseMenuHost.coverPauseMenu()
                    overlays.showLuaScriptsDialog(it.scripts)
                }
                EmulatorUiEvent.ShowPendingSubmissionsDialog -> overlays.showPendingSubmissionsDialog()
                EmulatorUiEvent.SwapScreens -> swapScreensForPlayer()
            }
        }
        collectWhile(Lifecycle.State.CREATED, viewModel.isPlayingWithOthers) { frontendInputHandler.onPlayingWithOthersChanged(it) }
        collectWhile(Lifecycle.State.STARTED, viewModel.rumbleEvent) {
            when (it) {
                is RumbleEvent.RumbleStart -> emulatorRumbleManager.startRumbling()
                RumbleEvent.RumbleStop -> emulatorRumbleManager.stopRumbling()
            }
        }
        collectLatestWhile(Lifecycle.State.CREATED, viewModel.emulatorState) {
            // Every session change passes here: GBA to DS, DS to GBA, a game to firmware
            updateDisplaysForSystem()
            launchCardHost.onStateChanged(it)
            if (!it.isRunning()) {
                // Another game took the place of the one the menu was opened in
                pauseMenuHost.closePauseMenu()
            }
            when (it) {
                is EmulatorState.Uninitialized -> hideGame()
                is EmulatorState.ValidatingFirmware -> {
                    hideGame()
                    emulatorMotionManager.stop()
                    emulatorLaunchValidatorDelegate.validateFirmware(it.consoleType)
                }
                is EmulatorState.ValidatingRom -> {
                    LaunchStepLog.mark("ValidatingRom seen")
                    hideGame()
                    emulatorMotionManager.stop()
                    emulatorLaunchValidatorDelegate.validateRom(it.rom)
                }
                EmulatorState.LoadingFirmware,
                EmulatorState.LoadingRom -> hideGame()
                is EmulatorState.RunningRom,
                is EmulatorState.RunningFirmware -> {
                    frontendInputHandler.resetFastForward()
                    reapplyLuaUiSettings()
                    applyScreenSettings()
                    performanceOverlay.setGameRunning(true)
                    performanceOverlay.setUsesBarAboveScreen((it as? EmulatorState.RunningRom)?.rom?.system == RomSystem.GBA)
                    binding.viewLayoutControls.isVisible = true
                    backPressedCallback.isEnabled = true
                    if (it is EmulatorState.RunningRom) {
                        startMotionManagerIfNeeded(it.rom)
                    }
                    // Also the answer "OK" to a stop question: the new session is the one that frees the screen
                    gbaScreenMover.scheduleFreeScreenReport()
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
                    hideGame()
                    showRomLoadErrorDialog(R.string.error_load_rom_message)
                }
                is EmulatorState.RomFolderUnreadableError -> {
                    hideGame()
                    showRomLoadErrorDialog(R.string.error_rom_folder_unreadable_message)
                }
                is EmulatorState.RomFolderAccessLostError -> {
                    hideGame()
                    showRomFolderAccessLostDialog()
                }
                is EmulatorState.FirmwareLoadError -> {
                    hideGame()
                    showFirmwareLoadErrorDialog(it)
                }
                is EmulatorState.RomNotFoundError -> {
                    hideGame()
                    showRomNotFoundDialog(it.romPath)
                }
            }
        }
        collectWhile(Lifecycle.State.STARTED, WindowInfoTracker.getOrCreate(this@EmulatorActivity).windowLayoutInfo(this@EmulatorActivity)) {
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
        collectWhile(Lifecycle.State.CREATED, appForegroundStateObserver.onAppMovedToBackgroundEvent) {
            emulatorDisplays.dismissPresentation()
        }
        coverMascotSession = createCoverMascotSession(rindMoods).also { it.register() }
        LaunchStepLog.mark("activity onCreate end")
    }

    private fun createRindMoodFlow(): Flow<RindMood> {
        // Not the emulator's own pause, which a save state uses too; the game stays resumed while the player uses the other screen
        val isPaused = combine(isGamePausedByOverlay, lifecycle.currentStateFlow) { isPausedByOverlay, state ->
            isPausedByOverlay || !state.isAtLeast(Lifecycle.State.RESUMED)
        }
        return rindMoodFlow(applicationContext, isPaused, viewModel.stateSavedEvent, isFastForwarding)
    }

    private fun createCoverMascotSession(moods: Flow<RindMood>): CoverMascotSession {
        return CoverMascotSession(
            activity = this,
            secondaryDisplaySelector = secondaryDisplaySelector,
            requestLimiter = coverRequestLimiter,
            gameRunning = viewModel.emulatorState.map { it.isRunning() },
            moods = moods,
            settingsRepository = settingsRepository,
            onDisplaysChanged = ::updateDisplays,
        )
    }

    /** Whether another app or the launcher is over the mascot beside this game. */
    fun isMascotCovered() = gbaMascotHost?.isCovered() == true

    /** Called by DualScreenLayoutController when the player left a GBA game for the launcher or another app. */
    fun onGameLeft(wasMascotCovered: Boolean) {
        gbaMascotHost?.onGameLeft(wasMascotCovered)
    }

    /** Collects [flow] in [lifecycleScope] while the screen is at least in [state], from the start again each time it gets there. */
    private fun <T> collectWhile(state: Lifecycle.State, flow: Flow<T>, block: suspend (T) -> Unit) {
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(state) {
                flow.collect { block(it) }
            }
        }
    }

    /** As [collectWhile], but a new value cancels the [block] still running for the one before. */
    private fun <T> collectLatestWhile(state: Lifecycle.State, flow: Flow<T>, block: suspend (T) -> Unit) {
        lifecycleScope.launch {
            lifecycle.repeatOnLifecycle(state) {
                flow.collectLatest { block(it) }
            }
        }
    }

    override fun onStart() {
        super.onStart()
        isActivityStarted = true
        updateDisplays()
        getSystemService<DisplayManager>()?.registerDisplayListener(emulatorDisplays.displayListener, null)
        getSystemService<InputManager>()?.registerInputDeviceListener(connectedControllerManager, null)
        connectedControllerManager.startTrackingControllers()
        frameRenderCoordinator.addSurface(binding.surfaceMain)
        performanceLogger.logEvent("activity_start")
    }

    /** After a dialog over the paused game closed: back to the pause menu if one is open, else to the game. */
    private fun returnToSession() {
        if (!pauseMenuHost.returnToPauseMenu()) {
            viewModel.resumeEmulator()
        }
    }

    private fun updateDisplays() {
        val currentDisplay = ContextCompat.getDisplayOrDefault(this)
        keepsOtherScreenFree = getSessionKeepsOtherScreenFree()
        val secondaryDisplay = if (keepsOtherScreenFree) null else secondaryDisplaySelector.getSecondaryDisplay(this)
        // Mode IDs are per display (e.g. a foldable's inner and cover screens), so the mode must be picked again when displays change
        updateDisplayModeLock(currentDisplay)

        val displays = deviceLayoutDisplayMapper.mapDisplaysToLayoutDisplays(currentDisplay, secondaryDisplay)
        viewModel.setConnectedDisplays(displays)
        displays.mainScreenDisplay.let {
            performanceLogger.logStateChange("display", "${it.id} ${it.width}x${it.height}")
        }

        emulatorDisplays.showExternalDisplay(secondaryDisplay)
        launchCardHost.onDisplaysChanged()

        gbaScreenMover.scheduleFreeScreenReport()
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
        stopQuestion.handleLaunchRequest(intent)
    }

    /** The player said OK to "Stop emulation?" for [launchIntent]. */
    private fun switchToNewGame(launchIntent: Intent, launchIntentArgs: LaunchArgs) {
        // The new game gets a task of its own, not one over our library, and starts now while Android still allows it; EmulatorStartGate holds it until onCleared()
        val leavesBottomPanel = gameTaskStarter.leavesBottomPanel(launchIntent, launchIntentArgs)
        val taskToLeave = gameTaskStarter.findTaskToLeave(launchIntent) ?: if (leavesBottomPanel) gameTaskStarter.findOwnTask() else null
        if (taskToLeave != null || leavesBottomPanel) {
            DebugLog.event { "The new game gets a task of its own; task $taskId closes" }
            isReplacedByNewGame = true
            viewModel.stopGame()
            // Before the task goes, so isFinishing is set at once and the new start is not handed back to this activity
            finish()
            // Null when Android does not list the task; finish() then closes it, as this activity is alone in it
            taskToLeave?.finishAndRemoveTask()
            gameTaskStarter.startInOwnTask(launchIntent)
            return
        }
        setIntent(launchIntent)
        viewModel.relaunchWithNewArgs(launchIntentArgs)
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putBoolean(STATE_KEEPS_OTHER_SCREEN_FREE, keepsOtherScreenFree)
    }

    override fun onResume() {
        super.onResume()
        pauseMenuHost.onActivityResumed()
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
        gbaScreenMover.onTopResumedActivityChanged(isTopResumedActivity)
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

    /** Pins the window to a mode of the display, as some devices ignore the surface's hint. */
    private fun updateDisplayModeLock(display: Display) {
        val rule = GbaScreenPlacement.windowModeRule(
            isGbaSession = keepsOtherScreenFree,
            gameDisplayId = display.displayId,
            bottomPanelId = if (keepsOtherScreenFree) builtInPanels.getBottomPanelId() else null,
            isLock60HzEnabled = displayLock60HzEnabled,
            isFastForwarding = frontendInputHandler.isFastForwardActive,
        )
        val preferredModeId = when (rule) {
            GbaScreenPlacement.WindowModeRule.NONE -> null
            GbaScreenPlacement.WindowModeRule.LOCK_60HZ -> display.find60HzMode()?.modeId
            GbaScreenPlacement.WindowModeRule.GBA_PANELS -> builtInPanels.findGbaMode(display)?.id
        } ?: 0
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
                emulatorDisplays.updateRendererScreenAreas()
            }

            emulatorDisplays.presentation?.apply {
                updateLayout(layoutConfiguration)
                layoutView.setLayoutComponentToggleState(LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, frontendInputHandler.fastForwardEnabled)
                layoutView.setLayoutComponentToggleState(LayoutComponent.BUTTON_MICROPHONE_TOGGLE, frontendInputHandler.microphoneEnabled)
            }
        } else {
            binding.viewLayoutControls.destroyLayout()
            emulatorDisplays.presentation?.layoutView?.destroyLayout()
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
            gbaScreenMover.moveGbaGameForPlayer()
            return
        }
        viewModel.luaUiOverrides.onPlayerChanged(LuaUiSetting.SWAP_SCREENS)
        swapScreensEverywhere()
        viewModel.onPlayerSwappedScreens(binding.viewLayoutControls.areScreensSwapped())
    }

    private fun swapScreensEverywhere() {
        binding.viewLayoutControls.swapScreens()
        emulatorDisplays.presentation?.swapScreens()
        viewModel.areScreensSwapped = binding.viewLayoutControls.areScreensSwapped()

        emulatorDisplays.updateRendererScreenAreas()
        // Swapping moves no views, so no layout pass would move the overlay to its screen's new place
        performanceOverlay.updatePlacement()
    }

    /** Gives the layouts' DS top screen to the camera's drags and pinches while they have a camera. */
    private fun updateWideCameraTouch() {
        val camera = wideCameraController.takeIf { it.hasSettings }
        binding.viewLayoutControls.setWideCamera(camera)
        emulatorDisplays.presentation?.layoutView?.setWideCamera(camera)
    }

    private fun setupInputHandling(controllerConfiguration: ControllerConfiguration) {
        if (::nativeInputListener.isInitialized) {
            // Each start collects the mapping again, and an unchanged one keeps track of what is held
            if (nativeInputListener.controllerConfiguration === controllerConfiguration) return
            nativeInputListener.releaseHeldInputs()
        }
        nativeInputListener = InputProcessor(controllerConfiguration, melonTouchHandler, frontendInputHandler)
        isRightStickFreeForCamera = listOf(MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ).all { axis ->
            InputConfig.Assignment.Axis.Direction.entries.all { controllerConfiguration.axisToInput(axis, it) == null }
        }
    }

    private fun disableScreenTimeOut() {
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }

    private fun enableScreenTimeOut() {
        window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        // The menu may be on the presentation, whose window never takes key focus, so its keys come from here wherever it is
        if (pauseMenuHost.handleKey(event))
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

    private fun showRomFolderAccessLostDialog() {
        activeOverlays.addActiveOverlay(EmulatorOverlay.ROM_LOAD_ERROR_DIALOG)
        MaterialAlertDialogBuilder(this)
            .setCancelable(false)
            .setTitle(R.string.error_load_rom)
            .setMessage(R.string.error_rom_folder_access_lost_message)
            .setPositiveButton(R.string.choose_folder) { _, _ ->
                // The picker opens at a document, so the folder's tree URI is turned into one
                val folder = viewModel.lostRomFolder?.let { DocumentFile.fromTreeUri(this, it)?.uri }
                viewModel.onRomFolderPickerOpened()
                romFolderLauncher.launch(folder)
            }
            .setNegativeButton(R.string.cancel) { _, _ -> finish() }
            .show()
    }

    private fun persistRomFolderAccess(folder: Uri): Boolean {
        if (directoryAccessValidator.getDirectoryAccessForPermission(folder, Permission.READ_WRITE) != DirectoryAccessValidator.DirectoryAccessResult.OK) {
            return false
        }
        return try {
            uriPermissionManager.persistDirectoryPermissions(folder, Permission.READ_WRITE)
            true
        } catch (e: SecurityException) {
            DebugLog.warn(DebugLog.TAG, "The provider gives no lasting write access to $folder", e)
            false
        }
    }

    /** A picker's result comes before onResume(), and finishing there skips the onPause() that DualScreenLayoutController needs. */
    private fun finishOnceResumed() {
        lifecycleScope.launch { withResumed { finish() } }
    }

    private fun showInvalidRomFolderDialog() {
        MaterialAlertDialogBuilder(this)
            .setCancelable(false)
            .setTitle(R.string.error_invalid_directory)
            .setMessage(R.string.error_invalid_directory_description)
            .setPositiveButton(R.string.ok) { _, _ -> finish() }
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

    private fun hideGame() {
        binding.viewLayoutControls.isInvisible = true
        performanceOverlay.setGameRunning(false)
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
        // An open menu follows a switch between dark and light
        pauseMenuHost.updateLook()
        // After a display move the app still reports the old display; one frame of delay fixes it
        handler.post {
            updateDisplays()
        }
    }

    override fun finish() {
        coverMascotSession?.onFinishing()
        gbaMascotHost?.close()
        super.finish()
    }

    override fun onStop() {
        super.onStop()
        isActivityStarted = false
        // A game left with Home on the upper panel would cover the menus on the lower one; onStart() recreates the presentation
        if (settingsRepository.isDualScreenLayoutEnabled()) {
            emulatorDisplays.dismissPresentation()
        }
        getSystemService<DisplayManager>()?.unregisterDisplayListener(emulatorDisplays.displayListener)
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
        launchCardHost.hide()
        pauseMenuHost.release()
        handler.removeCallbacks(refreshAfterResume)
        gbaScreenMover.release()
        if (!isChangingConfigurations) {
            gbaMascotHost?.close()
        }
        audioFocusManager.abandonFocus()
        emulatorMotionManager.stop()
        frameRenderCoordinator.stop()
        emulatorDisplays.presentation?.dismiss()
        // Its listeners then ignore it, so nothing resumes or reports on a destroyed activity
        stopQuestion.release()
        performanceOverlay.release()
    }
}