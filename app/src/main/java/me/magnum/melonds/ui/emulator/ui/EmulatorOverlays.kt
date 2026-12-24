package me.magnum.melonds.ui.emulator.ui

import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import kotlinx.coroutines.flow.filterIsInstance
import me.magnum.melonds.domain.model.emulator.LuaScriptStatus
import me.magnum.melonds.domain.model.rewind.RewindWindowPosition
import me.magnum.melonds.ui.emulator.EmulatorRetroAchievementsViewModel
import me.magnum.melonds.ui.emulator.EmulatorViewModel
import me.magnum.melonds.ui.emulator.component.EmulatorOverlayTracker
import me.magnum.melonds.ui.emulator.model.EmulatorOverlay
import me.magnum.melonds.ui.emulator.model.RAEventUi
import me.magnum.melonds.ui.emulator.model.RewindWindowState
import me.magnum.melonds.domain.model.rewind.RewindWindow
import me.magnum.melonds.ui.theme.GameOverlayTheme

/** The emulator screen's Compose overlays and dialogs, with the state that shows them; [returnToSession] goes back to the pause menu a dialog was opened from, or resumes the game. */
class EmulatorOverlays(
    private val viewModel: EmulatorViewModel,
    private val activeOverlays: EmulatorOverlayTracker,
    private val returnToSession: () -> Unit,
) {
    private val rewindWindowState = mutableStateOf<RewindWindowState>(RewindWindowState.Hidden)
    private val isAchievementListShown = mutableStateOf(false)
    private val luaScriptsDialogState = mutableStateOf<List<LuaScriptStatus>?>(null)
    private val luaScriptOptionsDialogState = mutableStateOf<LuaScriptOptionsDialogState?>(null)
    private val isPendingSubmissionsDialogShown = mutableStateOf(false)

    /** All overlays in their drawing order; [pauseMenu] goes between the Lua dialogs and the pending submissions dialog. */
    @Composable
    fun Content(achievementsViewModel: EmulatorRetroAchievementsViewModel, pauseMenu: @Composable () -> Unit) {
        LaunchedEffect(Unit) {
            viewModel.achievementsEvent.filterIsInstance<RAEventUi.Reset>().collect {
                achievementsViewModel.onSessionReset()
            }
        }

        GameOverlayTheme {
            AchievementUpdatesUi(viewModel)

            RewindWindowUi(
                state = rewindWindowState.value,
                onRewindSaveStateSelected = { state ->
                    viewModel.rewindToState(state)
                    closeRewindWindow()
                },
                onDismiss = ::closeRewindWindow,
            )
        }

        if (isAchievementListShown.value) {
            AchievementListDialog(
                viewModel = achievementsViewModel,
                gameScreens = viewModel.openPauseMenu?.frozenScreens.orEmpty(),
                onDismiss = {
                    activeOverlays.removeActiveOverlay(EmulatorOverlay.ACHIEVEMENTS_DIALOG)
                    returnToSession()
                    isAchievementListShown.value = false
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

        pauseMenu()

        if (isPendingSubmissionsDialogShown.value) {
            PendingSubmissionsDialog(
                pendingSubmissionsSummaryFlow = viewModel.pendingSubmissionsSummary,
                onExit = { viewModel.exitEmulator(force = true) },
                onCancel = {
                    activeOverlays.removeActiveOverlay(EmulatorOverlay.PENDING_SUBMISSION_CONFIRM_EXIT)
                    viewModel.resumeEmulator()
                    isPendingSubmissionsDialogShown.value = false
                }
            )
        }
    }

    fun showAchievementList() {
        activeOverlays.addActiveOverlay(EmulatorOverlay.ACHIEVEMENTS_DIALOG)
        isAchievementListShown.value = true
    }

    fun showPendingSubmissionsDialog() {
        activeOverlays.addActiveOverlay(EmulatorOverlay.PENDING_SUBMISSION_CONFIRM_EXIT)
        isPendingSubmissionsDialogShown.value = true
    }

    fun showLuaScriptsDialog(scripts: List<LuaScriptStatus>) {
        activeOverlays.addActiveOverlay(EmulatorOverlay.LUA_SCRIPTS_DIALOG)
        luaScriptsDialogState.value = scripts
    }

    private fun closeLuaScriptsDialog() {
        luaScriptsDialogState.value = null
        activeOverlays.removeActiveOverlay(EmulatorOverlay.LUA_SCRIPTS_DIALOG)
        returnToSession()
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
        returnToSession()
    }

    fun showRewindWindow(rewindWindow: RewindWindow, windowPosition: RewindWindowPosition) {
        activeOverlays.addActiveOverlay(EmulatorOverlay.REWIND_WINDOW)
        rewindWindowState.value = RewindWindowState.Visible(rewindWindow, windowPosition)
    }

    private fun closeRewindWindow() {
        activeOverlays.removeActiveOverlay(EmulatorOverlay.REWIND_WINDOW)
        rewindWindowState.value = RewindWindowState.Hidden
        viewModel.resumeEmulator()
    }
}
