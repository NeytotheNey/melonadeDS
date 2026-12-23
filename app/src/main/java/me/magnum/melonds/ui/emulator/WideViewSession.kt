package me.magnum.melonds.ui.emulator

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.WidescreenLaunch
import me.magnum.melonds.domain.repositories.LayoutsRepository
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.domain.services.EmulatorManager
import me.magnum.melonds.impl.layout.UILayoutProvider
import me.magnum.melonds.ui.emulator.camera.WideCameraSettings
import me.magnum.melonds.ui.emulator.camera.WideCameraState

/** The wide view of an emulator session: the width the game renders at and the WideMelon camera's state. */
class WideViewSession(
    private val settingsRepository: SettingsRepository,
    private val layoutsRepository: LayoutsRepository,
    private val romsRepository: RomsRepository,
    private val uiLayoutProvider: UILayoutProvider,
    private val emulatorManager: EmulatorManager,
    private val sessionLayoutFlow: Flow<LayoutConfiguration?>,
    private val viewModelScope: CoroutineScope,
    private val sessionCoroutineScope: CoroutineScope,
    private val getLibraryRom: suspend (Rom) -> Rom?,
) {

    // The WideMelon camera's state: session number, settings (null while off) and start zoom; main thread only
    private val _wideCameraState = MutableStateFlow(WideCameraState(session = 0, settings = null, startZoom = 1f))
    val wideCameraState = _wideCameraState.asStateFlow()
    // The ROM the camera's picks are remembered for, the one this camera session launched; main thread only
    private var wideCameraRom: Rom? = null
    // The zoom the core renders the camera window for: the remembered start zoom, then what the camera asks for
    private val wideCameraRenderZoom = MutableStateFlow(1f)

    /** The zoom the core renders the camera window for now. */
    val renderZoom: Float
        get() = wideCameraRenderZoom.value

    /** A new session: the camera starts over, and picks still on their way from the last one are dropped. */
    fun reset() {
        _wideCameraState.value = WideCameraState(session = _wideCameraState.value.session + 1, settings = null, startZoom = 1f)
        wideCameraRom = null
        wideCameraRenderZoom.value = 1f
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
            // The provider can still hold the previous session's layout, so only one matching the session's counts
            val shownLayouts = combine(sessionLayoutFlow, uiLayoutProvider.currentLayoutWithConfiguration) { sessionLayout, providerLayout ->
                providerLayout?.takeIf { sessionLayout != null && it.first == sessionLayout }
            }
            combine(shownLayouts, wideCameraRenderZoom) { shownLayout, renderZoom -> shownLayout?.let { it to renderZoom } }.collect {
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
        // The camera's remembered zoom from the newest config, since the last session may have picked one after this rom was read
        val startZoom = newestRom.config.mods.validWideCameraZoom
        _wideCameraState.update { it.copy(startZoom = startZoom) }
        wideCameraRenderZoom.value = startZoom
        wideCameraRom = rom
        return widescreenLaunch to newestRom
    }
}
