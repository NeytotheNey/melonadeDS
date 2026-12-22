package me.magnum.melonds.ui.emulator.lua

import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.receiveAsFlow
import me.magnum.melonds.domain.model.camera.WideCameraRequest
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.Shade
import me.magnum.melonds.domain.model.render.Sun
import me.magnum.melonds.domain.model.render.TiltShift
import me.magnum.melonds.domain.services.EmulatorManager
import me.magnum.melonds.ui.emulator.LuaLayoutRequests
import me.magnum.melonds.ui.emulator.LuaWideCameraRequests
import me.magnum.melonds.ui.emulator.getLuaLayoutRequest
import me.magnum.melonds.ui.emulator.model.LuaUiEvent
import java.util.UUID

/** The Lua UI events of the emulator session and what the running scripts ask of the screen: layout, effects and the WideMelon camera. */
class LuaSessionRequests(private val emulatorManager: EmulatorManager) {

    // Unbounded, since a script's on_load can send several requests at once; events are tagged with their session so stale ones are dropped
    private val _uiEvent = Channel<Pair<Int, LuaUiEvent>>(Channel.UNLIMITED)
    // SessionEnded is never dropped, since it undoes what the ended session's scripts did
    val uiEvent = _uiEvent.receiveAsFlow()
        .filter { (session, event) -> session == uiEventSession || event is LuaUiEvent.SessionEnded }
        .map { it.second }
    // Changed on the main thread whenever a session starts or stops, so nothing matches it while no session runs
    private var uiEventSession = 0

    // Layout a script asked for, or null for the player's; main thread only
    private val layoutRequests = LuaLayoutRequests()
    private val _layoutId = MutableStateFlow<UUID?>(null)
    val layoutId = _layoutId.asStateFlow()
    // The ids of the player's layouts, or null until they're read; main thread only
    var existingLayoutIds: Set<UUID>? = null

    // Blur scripts asked for with melon.screen.tilt_shift(), or null for none; main thread only
    private val tiltShiftRequests = LuaEffectRequests<TiltShift> { it.isOff }
    private val _tiltShift = MutableStateFlow<TiltShift?>(null)
    val tiltShift = _tiltShift.asStateFlow()

    // Bloom and vignette scripts asked for with melon.screen.bloom() and vignette(), or null for neither; main thread only
    private val bloomRequests = LuaEffectRequests<Bloom> { it.isOff }
    private val _bloom = MutableStateFlow<Bloom?>(null)
    val bloom = _bloom.asStateFlow()

    // The depth of field scripts asked for with melon.screen.depth_of_field(), or null for none; main thread only
    private val depthOfFieldRequests = LuaEffectRequests<DepthOfField> { it.isOff }
    private val _depthOfField = MutableStateFlow<DepthOfField?>(null)
    val depthOfField = _depthOfField.asStateFlow()

    // The shading scripts asked for with melon.screen.shade(), or null for none; main thread only
    private val shadeRequests = LuaEffectRequests<Shade> { it.isOff }
    private val _shade = MutableStateFlow<Shade?>(null)
    val shade = _shade.asStateFlow()

    // The sun shadows scripts asked for with melon.screen.sun(), or null for none; main thread only
    private val sunRequests = LuaEffectRequests<Sun> { it.isOff }
    private val _sun = MutableStateFlow<Sun?>(null)
    val sun = _sun.asStateFlow()

    // What scripts ask of the WideMelon camera with melon.wide; main thread only
    private val wideCameraRequests = LuaWideCameraRequests()
    private val _wideCamera = MutableStateFlow(WideCameraRequest.NONE)
    val wideCamera = _wideCamera.asStateFlow()

    fun onTiltShiftRequest(scriptId: Int, tiltShift: TiltShift) {
        _tiltShift.value = tiltShiftRequests.onScriptRequest(scriptId, tiltShift)
    }

    fun onBloomRequest(scriptId: Int, bloom: Bloom) {
        _bloom.value = bloomRequests.onScriptRequest(scriptId, bloom)
    }

    fun onDepthOfFieldRequest(scriptId: Int, depthOfField: DepthOfField) {
        _depthOfField.value = depthOfFieldRequests.onScriptRequest(scriptId, depthOfField)
    }

    fun onShadeRequest(scriptId: Int, shade: Shade) {
        _shade.value = shadeRequests.onScriptRequest(scriptId, shade)
    }

    fun onSunRequest(scriptId: Int, sun: Sun) {
        _sun.value = sunRequests.onScriptRequest(scriptId, sun)
    }

    fun onWideCameraRequest(scriptId: Int, request: WideCameraRequest) {
        _wideCamera.value = wideCameraRequests.onScriptRequest(scriptId, request)
    }

    /** The player picked another layout by hand, which wins over the scripts. */
    fun onPlayerChangedLayout() {
        _layoutId.value = layoutRequests.onPlayerChanged()
    }

    /** Ends the current session's Lua UI events, dropping anything still queued. */
    fun endSession() {
        uiEventSession++
        send(LuaUiEvent.SessionEnded)
    }

    /** Sends a Lua UI event to the screen, tagged with the current session, and updates the layout and blur requests. */
    fun send(event: LuaUiEvent) {
        when (event) {
            is LuaUiEvent.ScriptStopped -> {
                _layoutId.value = layoutRequests.onScriptStopped(event.scriptId)
                _tiltShift.value = tiltShiftRequests.onScriptStopped(event.scriptId)
                _bloom.value = bloomRequests.onScriptStopped(event.scriptId)
                _depthOfField.value = depthOfFieldRequests.onScriptStopped(event.scriptId)
                _shade.value = shadeRequests.onScriptStopped(event.scriptId)
                _sun.value = sunRequests.onScriptStopped(event.scriptId)
                _wideCamera.value = wideCameraRequests.onScriptStopped(event.scriptId)
            }
            is LuaUiEvent.ScriptStarted -> {
                layoutRequests.onScriptStarted(event.scriptId)
                tiltShiftRequests.onScriptStarted(event.scriptId)
                bloomRequests.onScriptStarted(event.scriptId)
                depthOfFieldRequests.onScriptStarted(event.scriptId)
                shadeRequests.onScriptStarted(event.scriptId)
                sunRequests.onScriptStarted(event.scriptId)
                wideCameraRequests.onScriptStarted(event.scriptId)
            }
            LuaUiEvent.SessionEnded -> {
                _layoutId.value = layoutRequests.onSessionEnded()
                _tiltShift.value = tiltShiftRequests.onSessionEnded()
                _bloom.value = bloomRequests.onSessionEnded()
                _depthOfField.value = depthOfFieldRequests.onSessionEnded()
                _shade.value = shadeRequests.onSessionEnded()
                _sun.value = sunRequests.onSessionEnded()
                _wideCamera.value = wideCameraRequests.onSessionEnded()
            }
            is LuaUiEvent.SessionStarted,
            is LuaUiEvent.Request -> { }
        }
        _uiEvent.trySend(uiEventSession to event)
    }

    /** A script asked for the layout its option [optionKey] names, or for the player's layout back (null). */
    fun onLayoutRequest(scriptId: Int, optionKey: String?) {
        val script = emulatorManager.getLuaScript(scriptId) ?: return
        // Until the layouts are read, every layout is taken to exist; a missing one is caught when it's shown
        val layoutIds = existingLayoutIds
        val request = getLuaLayoutRequest(script.options, script.optionValues, optionKey) { layoutIds?.contains(it) ?: true }
        _layoutId.value = layoutRequests.onScriptRequest(scriptId, request)
    }
}
