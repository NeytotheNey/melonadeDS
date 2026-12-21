package me.magnum.melonds.ui.emulator.render

import android.hardware.display.DisplayManager
import android.os.Build
import android.os.Handler
import android.view.Display
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.Lifecycle
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.ui.emulator.DSRenderer
import me.magnum.melonds.ui.emulator.EmulatorViewModel
import me.magnum.melonds.ui.emulator.RuntimeLayoutComponentViewBuilderFactory
import me.magnum.melonds.ui.emulator.RuntimeLayoutView
import me.magnum.melonds.ui.emulator.camera.WideCameraController
import me.magnum.melonds.ui.emulator.component.EmulatorOverlayTracker
import me.magnum.melonds.ui.emulator.input.ConnectedControllerManager
import me.magnum.melonds.ui.emulator.input.EmulatorFrontendInput
import me.magnum.melonds.ui.emulator.input.MelonTouchHandler
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlayController
import me.magnum.melonds.ui.emulator.pause.PauseMenuHost

/** The emulator screen's presentation on the second display, and the main screen renderer's screen areas. */
internal class EmulatorDisplays(
    private val activity: AppCompatActivity,
    private val handler: Handler,
    private val viewModel: EmulatorViewModel,
    private val frameRenderCoordinator: FrameRenderCoordinator,
    private val frontendInputHandler: EmulatorFrontendInput,
    private val melonTouchHandler: MelonTouchHandler,
    private val wideCameraController: WideCameraController,
    private val connectedControllerManager: ConnectedControllerManager,
    private val mainLayoutView: RuntimeLayoutView,
    private val mainScreenRenderer: DSRenderer,
    private val activeOverlays: EmulatorOverlayTracker,
    private val performanceOverlay: PerformanceOverlayController,
    private val pauseMenuHost: PauseMenuHost,
    private val updateDisplays: () -> Unit,
) {
    var presentation: ExternalPresentation? = null
        private set

    val displayListener = object : DisplayManager.DisplayListener {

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

    /** Dismisses the presentation, if there is one, and drops it at once. */
    fun dismissPresentation() {
        presentation?.dismiss()
        presentation = null
        performanceOverlay.setPresentation(null)
        pauseMenuHost.updatePauseMenuHost()
    }

    fun showExternalDisplay(secondaryDisplay: Display?) {
        // A presentation that dismissed itself (its display changed or went away) is made again
        if (presentation?.display?.displayId == secondaryDisplay?.displayId && (secondaryDisplay == null || presentation?.isShowing == true)) {
            return
        }

        dismissPresentation()

        if (secondaryDisplay != null) {
            presentation = ExternalPresentation(
                context = activity,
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
                if (mainLayoutView.areScreensSwapped()) {
                    swapScreens()
                }
                if (activeOverlays.hasActiveOverlays()) {
                    setPauseOverlayVisibility(true)
                }

                setOnDismissListener { onPresentationDismissed(this) }
                show()
            }
            performanceOverlay.setPresentation(presentation)
            pauseMenuHost.updatePauseMenuHost()
        }
    }

    // Ours are dropped right after dismiss(); one Android dismissed on its own (display changed or removed) is dropped here and made again
    private fun onPresentationDismissed(dismissed: ExternalPresentation) {
        if (presentation !== dismissed || activity.isFinishing || activity.isDestroyed) return
        presentation = null
        performanceOverlay.setPresentation(null)
        pauseMenuHost.updatePauseMenuHost()
        handler.post {
            if (activity.lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED) && !activity.isFinishing) {
                updateDisplays()
            }
        }
    }

    fun updateRendererScreenAreas() {
        wideCameraController.setScreensSwapped(mainLayoutView.areScreensSwapped())
        val touchScreenArea = mainLayoutView.applyScreenAreasTo(mainScreenRenderer)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            activity.window?.systemGestureExclusionRects = touchScreenArea
        }
    }
}
