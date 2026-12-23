package me.magnum.melonds.ui.cheats.ui

import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.SnackbarHostState
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.Game
import me.magnum.melonds.ui.cheats.model.CheatsScreenUiState
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.TerminalPageRow

@Composable
fun GameListScreen(
    games: CheatsScreenUiState<List<Game>>,
    snackbarHostState: SnackbarHostState,
    onGameClick: (Game) -> Unit,
    onBackClick: () -> Unit,
) {
    TerminalPage(stringResource(R.string.cheats), onBackClick, snackbarHostState = snackbarHostState) { padding ->
        CheatsContent(games, isEmpty = { it.isEmpty() }, emptyMessage = stringResource(R.string.no_cheats_found), padding) {
            LazyColumn(Modifier.fillMaxSize(), contentPadding = padding) {
                items(it) { game ->
                    TerminalPageRow(game.name, onClick = { onGameClick(game) })
                }
            }
        }
    }
}
