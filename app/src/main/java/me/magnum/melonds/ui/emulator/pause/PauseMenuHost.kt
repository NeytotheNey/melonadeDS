package me.magnum.melonds.ui.emulator.pause

import android.content.res.Configuration
import android.os.Handler
import android.view.KeyEvent
import android.view.SurfaceView
import android.view.View
import androidx.activity.ComponentActivity
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.core.view.WindowCompat
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.android.awaitFrame
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.extensions.cancelTouches
import me.magnum.melonds.ui.emulator.EmulatorViewModel
import me.magnum.melonds.ui.emulator.RuntimeLayoutView
import me.magnum.melonds.ui.emulator.component.EmulatorOverlayTracker
import me.magnum.melonds.ui.emulator.model.EmulatorOverlay
import me.magnum.melonds.ui.emulator.model.PauseMenu
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlayController
import me.magnum.melonds.ui.emulator.render.ExternalPresentation

/** The open pause menu and where it shows: on the presentation's display when there is one, on [activity]'s window otherwise. */
internal class PauseMenuHost(
    private val activity: ComponentActivity,
    private val handler: Handler,
    private val viewModel: EmulatorViewModel,
    private val activeOverlays: EmulatorOverlayTracker,
    private val settingsRepository: SettingsRepository,
    private val rootView: View,
    private val mainLayoutView: RuntimeLayoutView,
    private val mainSurfaceView: SurfaceView,
    private val presentation: () -> ExternalPresentation?,
    private val performanceOverlay: PerformanceOverlayController,
) {
    // A new state per open, kept here so the menu can move between the presentation and this window without losing it
    private val pauseMenuState = mutableStateOf<PauseMenuState?>(null)
    private val isPauseMenuOnPresentation = mutableStateOf(false)
    // The copy of the game's last frame for the open menu; main thread only
    private var freezeJob: Job? = null
    // From the start of a screen the menu opens until the activity is back; main thread only
    private var isScreenOpening = false
    // Ends a held on-screen button or drag under the menu
    private val cancelTouchesUnderPauseMenu = Runnable {
        if (pauseMenuState.value != null && !activity.isFinishing && !activity.isDestroyed) {
            rootView.cancelTouches()
            presentation()?.takeIf { it.isShowing }?.cancelTouches()
        }
    }
    private val pauseMenuActions = PauseMenuActions(
        onResume = { runFromPauseMenu { viewModel.resumeEmulator() } },
        onOptionSelected = { option ->
            if (option.returnsToMenu) {
                if (pauseMenuState.value?.cover() == true) viewModel.onPauseMenuOptionSelected(option)
            } else {
                runFromPauseMenu { viewModel.onPauseMenuOptionSelected(option) }
            }
        },
        onSaveToSlot = { slot -> runFromPauseMenu { viewModel.saveStateToSlot(slot) } },
        onLoadFromSlot = { slot -> runFromPauseMenu { viewModel.loadStateFromSlot(slot) } },
        onPerformanceOverlayChanged = { enabled ->
            viewModel.setPerformanceOverlayEnabled(enabled)
            performanceOverlay.applySettings(viewModel.getScreenSettings().performanceOverlay)
        },
        onDeleteSlot = { slot -> viewModel.deleteSaveStateSlot(slot) },
        loadSlots = { viewModel.loadSaveStateSlots() },
        multiplayer = viewModel.multiplayer,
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
                    SystemBarIcons(darkIcons = !menu.dark)
                    TerminalPauseMenu(menu, pauseMenuActions)
                }
            }
        }
    }

    /** Makes a shown status bar readable on the menu, then puts it back as the game has it. */
    @Composable
    private fun SystemBarIcons(darkIcons: Boolean) {
        DisposableEffect(darkIcons) {
            val controller = WindowCompat.getInsetsController(activity.window, rootView)
            val hadDarkIcons = controller.isAppearanceLightStatusBars
            controller.isAppearanceLightStatusBars = darkIcons
            onDispose { controller.isAppearanceLightStatusBars = hadDarkIcons }
        }
    }

    fun handleBackPressed() {
        val pauseMenu = pauseMenuState.value
        if (pauseMenu == null) {
            viewModel.pauseEmulator(true)
        } else if (pauseMenu.isCovered) {
            // A dialog gets its Back itself and a screen on its way can't be stopped, so this one is for a screen that is still being looked up
            if (!isScreenOpening) {
                viewModel.cancelOpeningScreen()
                returnToPauseMenu()
            }
        } else if (!pauseMenu.back()) {
            pauseMenuActions.onResume()
        }
    }

    /** Sends [event] to the open menu and returns true if it used it. */
    fun handleKey(event: KeyEvent): Boolean {
        return pauseMenuState.value?.handleKey(event, pauseMenuActions) == true
    }

    /** Shows the menu that was open before the activity was made again; one that was covered stays so until onResume(), after the results of what covered it. */
    fun restorePauseMenu() {
        val menu = viewModel.openPauseMenu ?: return
        pauseMenuState.value = menu
        activeOverlays.addActiveOverlay(EmulatorOverlay.PAUSE_MENU)
        updatePauseMenuHost()
    }

    /** Takes an open menu's keys and touches away while a dialog is over the game. */
    fun coverPauseMenu() {
        pauseMenuState.value?.cover()
    }

    /** Runs [launch] for a screen picked in the menu, unless the player went back to the menu before it was ready. */
    fun openScreen(launch: () -> Unit) {
        if (pauseMenuState.value?.isCovered != true) return
        isScreenOpening = true
        launch()
    }

    /** Gives an open menu the player back once nothing it opened is over it, with what can have changed meanwhile; false when no menu is open. */
    fun returnToPauseMenu(): Boolean {
        val menu = pauseMenuState.value ?: return false
        if (!activeOverlays.isOnlyActiveOverlay(EmulatorOverlay.PAUSE_MENU)) return true
        isScreenOpening = false
        menu.uncover()
        activity.lifecycleScope.launch {
            viewModel.getPauseMenuAfterChanges()?.let { if (pauseMenuState.value === menu) menu.refresh(it) }
        }
        return true
    }

    /** Back from a screen the menu opened, or from another app; a dialog the menu opened can still be there. */
    fun onActivityResumed() {
        if (pauseMenuState.value?.isCovered == true) {
            returnToPauseMenu()
        }
        updateLook()
    }

    /** Gives an open menu the theme and style the app has now. */
    fun updateLook() {
        pauseMenuState.value?.let {
            it.style = settingsRepository.getTerminalStyle()
            it.dark = isDarkTheme()
        }
    }

    fun showPauseMenu(pauseMenu: PauseMenu) {
        // Ignore repeated requests (e.g. a quick double tap on the menu button) while the menu is already open
        if (pauseMenuState.value != null) {
            return
        }

        activeOverlays.addActiveOverlay(EmulatorOverlay.PAUSE_MENU)
        // Posted, as the on-screen Pause button opens the menu mid-dispatch, before the touch targets are set
        handler.post(cancelTouchesUnderPauseMenu)
        val state = PauseMenuState(pauseMenu, settingsRepository.getTerminalStyle(), isDarkTheme(), findShownScreens(pauseMenu.system).size)
        pauseMenuState.value = state
        viewModel.openPauseMenu = state
        updatePauseMenuHost()
        freezeJob = activity.lifecycleScope.launch {
            // The menu's first frame goes first, since the copy and the UI take turns on the same render thread
            repeat(2) { awaitFrame() }
            // Looked up again, as a display or a layout can have changed meanwhile
            val pictures = findShownScreens(pauseMenu.system).map { captureFrozenScreen(it, handler) }
            if (pictures.isNotEmpty()) state.frozenScreens = pictures
        }
    }

    // The DS screens can be spread over both displays
    private fun findShownScreens(system: RomSystem?): List<ShownScreen> {
        val lowerSurface = presentation()?.let { GameSurface(it.layoutView, it.surfaceView) }
        return findShownScreens(listOfNotNull(GameSurface(mainLayoutView, mainSurfaceView), lowerSurface), system)
    }

    private fun isDarkTheme() = activity.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES

    /** Shows the open pause menu full screen on the presentation's display when there is one, so it covers the lower screen, and on this window otherwise. */
    fun updatePauseMenuHost() {
        val pauseMenu = pauseMenuState.value
        val hostPresentation = presentation()?.takeIf { pauseMenu != null && it.isShowing }
        isPauseMenuOnPresentation.value = hostPresentation != null
        presentation()?.setMenuContent(
            if (hostPresentation != null && pauseMenu != null) {
                { key(pauseMenu) { TerminalPauseMenu(pauseMenu, pauseMenuActions, dimWhileCovered = true) } }
            } else {
                null
            },
        )
    }

    /** Closes the pause menu after [action], once: a second tap that lands before the menu is gone does nothing. */
    private fun runFromPauseMenu(action: () -> Unit) {
        if (pauseMenuState.value?.isCovered != false) {
            return
        }

        action()
        closePauseMenu()
    }

    /** Closes a menu whose game has ended, as when another one takes its place; it does not touch the emulator. */
    fun closePauseMenu() {
        if (pauseMenuState.value == null) {
            return
        }

        handler.removeCallbacks(cancelTouchesUnderPauseMenu)
        freezeJob?.cancel()
        isScreenOpening = false
        pauseMenuState.value = null
        viewModel.openPauseMenu = null
        updatePauseMenuHost()
        activeOverlays.removeActiveOverlay(EmulatorOverlay.PAUSE_MENU)
    }

    /** Drops the posted touch cancel, for the activity's onDestroy(). */
    fun release() {
        handler.removeCallbacks(cancelTouchesUnderPauseMenu)
    }
}
