package me.magnum.melonds.ui.cheats.ui

import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import me.magnum.melonds.R
import me.magnum.melonds.ui.cheats.model.CheatsScreenUiState
import me.magnum.melonds.ui.common.TerminalLoading
import me.magnum.melonds.ui.common.terminal.TerminalMessage

/** The [list] of a cheats page once it is loaded, or [emptyMessage] when there is nothing in it. */
@Composable
internal fun <T> CheatsContent(state: CheatsScreenUiState<T>, isEmpty: (T) -> Boolean, emptyMessage: String, padding: PaddingValues, list: @Composable (T) -> Unit) {
    val fill = Modifier.fillMaxSize().padding(padding)
    when (state) {
        is CheatsScreenUiState.Loading -> TerminalLoading(fill)
        is CheatsScreenUiState.Ready -> if (isEmpty(state.data)) TerminalMessage(stringResource(R.string.terminal_no_cheats), emptyMessage, fill) else list(state.data)
    }
}
