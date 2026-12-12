package me.magnum.melonds.ui.emulator.pause

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import me.magnum.melonds.ui.common.pixel.PixelPalettes
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.emulator.model.PauseMenu

private const val DIALOG_MARGIN = 4

/** The pause menu in a dialog over the paused game; back and a tap outside resume the game, back on another tab returns to Game first. */
@Composable
fun PixelPauseMenuDialog(menu: PauseMenu, actions: PauseMenuActions) {
    Dialog(onDismissRequest = actions.onResume, properties = DialogProperties(usePlatformDefaultWidth = false)) {
        PixelTheme(PixelPalettes.CLASSIC) {
            val state = rememberPixelPauseMenuState(menu)
            BackHandler(enabled = state.tab != PauseMenuTab.GAME) {
                state.back()
            }
            PixelPauseMenu(state, actions, Modifier.padding(cellsDp(DIALOG_MARGIN)))
        }
    }
}
