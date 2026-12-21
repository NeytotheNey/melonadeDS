package me.magnum.melonds.ui.emulator.pause

import android.app.Activity
import android.os.Handler
import android.view.KeyEvent
import android.view.View
import androidx.compose.runtime.Composable
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.extensions.cancelTouches
import me.magnum.melonds.ui.common.pixel.toPixelPalette
import me.magnum.melonds.ui.emulator.EmulatorViewModel
import me.magnum.melonds.ui.emulator.component.EmulatorOverlayTracker
import me.magnum.melonds.ui.emulator.model.EmulatorOverlay
import me.magnum.melonds.ui.emulator.model.PauseMenu
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlayController
import me.magnum.melonds.ui.emulator.render.ExternalPresentation

/** The open pause menu and where it shows: on the presentation's display when there is one, on [activity]'s window otherwise. */
internal class PauseMenuHost(
    private val activity: Activity,
    private val handler: Handler,
    private val viewModel: EmulatorViewModel,
    private val activeOverlays: EmulatorOverlayTracker,
    private val settingsRepository: SettingsRepository,
    private val rootView: View,
    private val presentation: () -> ExternalPresentation?,
    private val performanceOverlay: PerformanceOverlayController,
) {
    // A new state per open, kept here so the menu can move between the presentation and this window without losing it
    private val pauseMenuState = mutableStateOf<PixelPauseMenuState?>(null)
    private val isPauseMenuOnPresentation = mutableStateOf(false)
    // Ends a held on-screen button or drag under the menu
    private val cancelTouchesUnderPauseMenu = Runnable {
        if (pauseMenuState.value != null && !activity.isFinishing && !activity.isDestroyed) {
            rootView.cancelTouches()
            presentation()?.takeIf { it.isShowing }?.cancelTouches()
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

    /** The menu on [activity]'s window, or a touch blocker there while the menu is on the presentation. */
    @Composable
    fun Content() {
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
    }

    fun handleBackPressed() {
        val pauseMenu = pauseMenuState.value
        if (pauseMenu == null) {
            viewModel.pauseEmulator(true)
        } else if (!pauseMenu.back()) {
            pauseMenuActions.onResume()
        }
    }

    /** Sends [event] to the open menu and returns true if it used it. */
    fun handleKey(event: KeyEvent): Boolean {
        return pauseMenuState.value?.handleKey(event, pauseMenuActions.onResume) == true
    }

    fun updatePalette() {
        pauseMenuState.value?.palette = currentPixelPalette()
    }

    fun showPauseMenu(pauseMenu: PauseMenu) {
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

    private fun currentPixelPalette() = settingsRepository.getPixelPalette().toPixelPalette(activity)

    /** Shows the open pause menu full screen on the presentation's display when there is one, so it covers the lower screen, and on this window otherwise. */
    fun updatePauseMenuHost() {
        val pauseMenu = pauseMenuState.value
        val hostPresentation = presentation()?.takeIf { pauseMenu != null && it.isShowing }
        isPauseMenuOnPresentation.value = hostPresentation != null
        presentation()?.setMenuContent(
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

    /** Drops the posted touch cancel, for the activity's onDestroy(). */
    fun release() {
        handler.removeCallbacks(cancelTouchesUnderPauseMenu)
    }
}
