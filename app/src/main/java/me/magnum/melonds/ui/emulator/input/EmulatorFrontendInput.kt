package me.magnum.melonds.ui.emulator.input

import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.ui.emulator.EmulatorViewModel
import me.magnum.melonds.ui.emulator.RuntimeLayoutView
import me.magnum.melonds.ui.emulator.camera.WideCameraController
import me.magnum.melonds.ui.emulator.model.LuaUiSetting
import me.magnum.melonds.ui.emulator.render.ExternalPresentation
import me.magnum.melonds.ui.emulator.render.FrameRenderCoordinator

/** The emulator screen's own buttons and hotkeys: fast-forward, microphone, controls, pause, reset, swap, quick save and load, rewind, camera zoom. */
class EmulatorFrontendInput(
    private val viewModel: EmulatorViewModel,
    private val layoutView: RuntimeLayoutView,
    private val presentation: () -> ExternalPresentation?,
    private val frameRenderCoordinator: FrameRenderCoordinator,
    private val wideCameraController: WideCameraController,
    private val swapScreens: () -> Unit,
    // The 60 Hz lock depends on fast-forward
    private val onFastForwardChanged: () -> Unit,
) : FrontendInputHandler() {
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
        layoutView.toggleSoftInputVisibility()
        presentation()?.layoutView?.toggleSoftInputVisibility()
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
        layoutView.setLayoutComponentToggleState(LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, fastForwardEnabled)
        presentation()?.layoutView?.setLayoutComponentToggleState(LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, fastForwardEnabled)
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
        onFastForwardChanged()
    }

    override fun onMicrophonePressed() {
        microphoneEnabled = !microphoneEnabled
        layoutView.setLayoutComponentToggleState(LayoutComponent.BUTTON_MICROPHONE_TOGGLE, microphoneEnabled)
        presentation()?.layoutView?.setLayoutComponentToggleState(LayoutComponent.BUTTON_MICROPHONE_TOGGLE, microphoneEnabled)
        MelonEmulator.setMicrophoneEnabled(microphoneEnabled)
    }

    override fun onResetPressed() {
        viewModel.resetEmulator()
    }

    override fun onSwapScreens() {
        swapScreens()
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
