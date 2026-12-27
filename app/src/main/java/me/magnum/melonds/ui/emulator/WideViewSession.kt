package me.magnum.melonds.ui.emulator

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.domain.model.camera.CameraScreen
import me.magnum.melonds.domain.model.camera.GbaExpandArea
import me.magnum.melonds.domain.model.camera.GbaExpandView
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomModsConfig
import me.magnum.melonds.domain.model.rom.config.WidescreenLaunch
import me.magnum.melonds.domain.repositories.LayoutsRepository
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.domain.services.EmulatorManager
import me.magnum.melonds.impl.layout.UILayoutProvider
import me.magnum.melonds.impl.roms.GbaExpandGames
import me.magnum.melonds.ui.emulator.camera.WideCameraSettings
import me.magnum.melonds.ui.emulator.camera.WideCameraState
import me.magnum.melonds.ui.emulator.launch.ExpectedLayout
import me.magnum.melonds.ui.emulator.launch.gbaScreenRect

// How long a start with EXPAND waits for the layout; one that turns the window has none before the game runs
private const val MAX_LAYOUT_WAIT_MILLIS = 300L

/** The wide view of an emulator session: the width the game renders at, or a GBA game's EXPAND area, and the WideMelon camera's state. */
class WideViewSession(
    private val settingsRepository: SettingsRepository,
    private val layoutsRepository: LayoutsRepository,
    private val romsRepository: RomsRepository,
    private val uiLayoutProvider: UILayoutProvider,
    private val emulatorManager: EmulatorManager,
    private val sessionLayoutFlow: Flow<LayoutConfiguration?>,
    private val viewModelScope: CoroutineScope,
    private val sessionCoroutineScope: CoroutineScope,
    private val gbaExpandGames: GbaExpandGames,
    private val getLibraryRom: suspend (Rom) -> Rom?,
) {

    // The WideMelon camera's state: session number, settings (null while off) and start zoom; main thread only
    private val _wideCameraState = MutableStateFlow(WideCameraState(session = 0, settings = null, startZoom = 1f))
    val wideCameraState = _wideCameraState.asStateFlow()
    // The ROM the camera's picks are remembered for, the one this camera session launched; main thread only
    private var wideCameraRom: Rom? = null
    // The zoom the core renders the camera window for: the remembered start zoom, then what the camera asks for
    private val wideCameraRenderZoom = MutableStateFlow(1f)
    // What EXPAND draws past the GBA game's screen for the layout and the zoom, null without it
    private val gbaExpandArea = MutableStateFlow<GbaExpandArea?>(null)

    /** The zoom the core renders the camera window for now. */
    val renderZoom: Float
        get() = wideCameraRenderZoom.value

    /** A new session: the camera starts over, and picks still on their way from the last one are dropped. */
    fun reset() {
        _wideCameraState.value = WideCameraState(session = _wideCameraState.value.session + 1, settings = null, startZoom = 1f)
        wideCameraRom = null
        wideCameraRenderZoom.value = 1f
        gbaExpandArea.value = null
        uiLayoutProvider.setGbaExpanded(false)
    }

    /** Sends the game the width the shown layout asks for when it changes, in wide sessions only, and syncs the camera settings. */
    fun startObservingWideViewWidth(widescreenLaunch: WidescreenLaunch, launchRenderZoom: Float) {
        if (!widescreenLaunch.isWideSession) {
            return
        }

        sessionCoroutineScope.launch {
            var currentWidth = widescreenLaunch.getRenderWidth(widescreenLaunch.viewWidth, launchRenderZoom)
            var currentMargin = widescreenLaunch.getRenderMargin(widescreenLaunch.viewWidth, launchRenderZoom)
            _wideCameraState.update { it.copy(settings = getWideCameraSettings(widescreenLaunch, widescreenLaunch.viewWidth)) }
            combine(observeShownLayout(), wideCameraRenderZoom) { shownLayout, renderZoom -> shownLayout?.let { it to renderZoom } }.collect {
                val (shownLayout, renderZoom) = it ?: return@collect
                val (layoutConfiguration, layout) = shownLayout
                val showWidth = widescreenLaunch.getViewWidth(layoutConfiguration, layout)
                val settings = getWideCameraSettings(widescreenLaunch, showWidth)
                if (settings == null) {
                    // The camera comes back on at its start zoom, so the render zoom waits there instead of resizing to the old one first
                    wideCameraRenderZoom.value = _wideCameraState.value.startZoom
                }
                val width = widescreenLaunch.getRenderWidth(showWidth, renderZoom)
                val margin = widescreenLaunch.getRenderMargin(showWidth, renderZoom)
                if (width != currentWidth || margin != currentMargin) {
                    currentWidth = width
                    currentMargin = margin
                    emulatorManager.setWideView(width, margin)
                }
                _wideCameraState.update { it.copy(settings = settings) }
            }
        }
    }

    // The provider can still hold the previous session's layout, so only one matching the session's counts
    private fun observeShownLayout(): Flow<Pair<LayoutConfiguration, UILayout>?> {
        return combine(sessionLayoutFlow, uiLayoutProvider.currentLayoutWithConfiguration) { sessionLayout, providerLayout ->
            providerLayout?.takeIf { sessionLayout != null && it.first == sessionLayout }
        }
    }

    /** Whether EXPAND is on for the GBA game [rom] and knows it, decided once per launch, with the newest copy of [rom] looked up for it. */
    suspend fun getGbaExpandLaunch(rom: Rom): Pair<Boolean, Rom> {
        val newestRom = getLibraryRom(rom) ?: rom
        val isExpanded = newestRom.config.mods.gbaExpand && gbaExpandGames.isKnown(newestRom)
        if (isExpanded) {
            startCamera(rom, newestRom)
        }
        uiLayoutProvider.setGbaExpanded(isExpanded)
        return isExpanded to newestRom
    }

    /** Keeps EXPAND's area and the camera on the shape of the layout's screen: [expectedLayout]'s until the game shows, then the shown one's. */
    fun startObservingGbaExpand(mods: RomModsConfig, expectedLayout: Flow<ExpectedLayout?>, emulatorRunning: Flow<Unit>) {
        val expectedLayouts = combine(expectedLayout, uiLayoutProvider.areGameButtonsHidden) { expected, areGameButtonsHidden ->
            if (areGameButtonsHidden) expected?.layoutWithoutButtons else expected?.layout
        }
        val views = combine(observeShownLayout(), expectedLayouts) { shown, expected -> (shown?.second ?: expected)?.gbaScreenRect }
            .filterNotNull()
            .map { GbaExpandView.forBox(it.width, it.height) }
        sessionCoroutineScope.launch {
            combine(views, wideCameraRenderZoom, ::Pair).collect { (view, renderZoom) ->
                val settings = getGbaCameraSettings(mods, view)
                gbaExpandArea.value = if (settings != null) view.getCameraArea(renderZoom) else view.getArea(zoom = 1f)
                _wideCameraState.update { it.copy(settings = settings) }
            }
        }
        // Before the game runs its launch asks for it, and the camera asks itself from its first frame on (WideCameraController)
        if (!mods.wideCamera) {
            sessionCoroutineScope.launch {
                combine(gbaExpandArea.filterNotNull(), emulatorRunning) { area, _ -> area }.collect { emulatorManager.setGbaWideView(it) }
            }
        }
    }

    /** EXPAND's area for a launch now, or null without it; any thread. */
    fun getGbaExpandArea(): GbaExpandArea? = gbaExpandArea.value

    /** Waits until the layout the game will show in gave the area, so the first frame already has the right size. */
    suspend fun awaitGbaExpandArea() {
        withTimeoutOrNull(MAX_LAYOUT_WAIT_MILLIS) { gbaExpandArea.filterNotNull().first() }
    }

    /** The camera's settings for a GBA game shown as [view], or null while off; with no room to zoom out they keep the zoom. */
    private fun getGbaCameraSettings(mods: RomModsConfig, view: GbaExpandView): WideCameraSettings? {
        if (!mods.wideCamera) {
            return null
        }
        return WideCameraSettings(view.showWidth, mods.wideCameraReturnToCenter, mods.wideCameraZoomOnText, view.maxWidth, view.showHeight, CameraScreen.GBA)
    }

    /** The camera's settings for a layout [showWidth] wide, or null while off, not wide, or with no room to zoom out. */
    private fun getWideCameraSettings(widescreenLaunch: WidescreenLaunch, showWidth: Int): WideCameraSettings? {
        val maxWidth = widescreenLaunch.getMaxRenderWidth(showWidth)
        val hasRoom = showWidth > 0 && maxWidth > showWidth
        return if (widescreenLaunch.isCameraOn && hasRoom) {
            WideCameraSettings(showWidth, widescreenLaunch.cameraReturnsToCenter, widescreenLaunch.cameraZoomsInOnText, maxWidth)
        } else {
            null
        }
    }

    /** The camera in [session] needs the core rendered for [zoom]; one from an earlier session is dropped. */
    fun onWideCameraRenderZoomNeeded(session: Int, zoom: Float) {
        if (session != _wideCameraState.value.session) {
            return
        }
        wideCameraRenderZoom.value = zoom
    }

    /** The player picked [zoom] in [session]; the camera starts there next time; one from an earlier session is dropped. */
    fun onWideCameraZoomPicked(session: Int, zoom: Float) {
        if (session != _wideCameraState.value.session) {
            return
        }
        _wideCameraState.update { it.copy(startZoom = zoom) }
        val rom = wideCameraRom ?: return
        viewModelScope.launch {
            // The config may have changed since launch, so the newest one is updated
            val currentRom = getLibraryRom(rom) ?: return@launch
            val mods = currentRom.config.mods
            if (mods.wideCameraZoom != zoom) {
                romsRepository.updateRomConfig(currentRom, currentRom.config.copy(mods = mods.copy(wideCameraZoom = zoom)))
            }
        }
    }

    /** Whether the game can be wide, its wide layout and starting width, decided once per launch, with the newest copy of [rom] looked up for it. */
    suspend fun getWidescreenLaunch(rom: Rom): Pair<WidescreenLaunch, Rom> {
        val mods = rom.config.mods
        // Asked for here, since the repository keeps its flows in a map without a lock
        val videoRenderer = settingsRepository.getVideoRenderer()
        val defaultAspect = settingsRepository.getDefaultWidescreenAspect()
        // In one go off the main thread, where each step would wait its turn behind the launch card's frames
        val (widescreenLaunch, newestRom) = withContext(Dispatchers.IO) {
            // The software renderer only does the normal width
            val isWideRenderer = videoRenderer.first() != VideoRenderer.SOFTWARE
            val wideLayout = mods.wideLayoutId?.let { layoutsRepository.getLayout(it) }
            WidescreenLaunch.resolve(mods, wideLayout, isWideRenderer, defaultAspect.first()) to (getLibraryRom(rom) ?: rom)
        }
        startCamera(rom, newestRom)
        return widescreenLaunch to newestRom
    }

    // The camera's remembered zoom from the newest config, since the last session may have picked one after this rom was read
    private fun startCamera(rom: Rom, newestRom: Rom) {
        val startZoom = newestRom.config.mods.validWideCameraZoom
        _wideCameraState.update { it.copy(startZoom = startZoom) }
        wideCameraRenderZoom.value = startZoom
        wideCameraRom = rom
    }
}
