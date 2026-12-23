package me.magnum.melonds.ui.cheats.ui

import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.SnackbarHostState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.Cheat
import me.magnum.melonds.domain.model.CheatSubmissionForm
import me.magnum.melonds.ui.cheats.model.CheatFormDialogState
import me.magnum.melonds.ui.cheats.model.CheatsScreenUiState
import me.magnum.melonds.ui.cheats.ui.cheatform.CheatFormDialog
import me.magnum.melonds.ui.common.TerminalMenuRow
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.TerminalPageAction
import me.magnum.melonds.ui.common.terminal.TerminalMenuItem
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd

@Composable
fun CheatListScreen(
    folderName: String?,
    cheats: CheatsScreenUiState<List<Cheat>>,
    isGbaGame: Boolean,
    snackbarHostState: SnackbarHostState,
    onCheatClick: (Cheat) -> Unit,
    onAddNewCheat: (CheatSubmissionForm) -> Unit,
    onUpdateCheat: (Cheat, CheatSubmissionForm) -> Unit,
    onDeleteCheatClick: (Cheat) -> Unit,
    onEnabledCheatsClick: () -> Unit,
    onBackClick: () -> Unit,
) {
    var cheatFormDialogState by rememberSaveable(stateSaver = CheatFormDialogState.Saver) { mutableStateOf(CheatFormDialogState.Hidden) }

    TerminalPage(
        title = stringResource(R.string.cheats),
        onBack = onBackClick,
        subtitle = folderName,
        snackbarHostState = snackbarHostState,
        actions = {
            if (cheats is CheatsScreenUiState.Ready) TerminalPageAction(stringResource(R.string.new_cheat), onClick = { cheatFormDialogState = CheatFormDialogState.NewCheat })
            TerminalPageAction(stringResource(R.string.enabled_cheats), onEnabledCheatsClick)
        },
    ) { padding ->
        CheatsContent(cheats, isEmpty = { it.isEmpty() }, emptyMessage = stringResource(R.string.folder_is_empty), padding) {
            LazyColumn(Modifier.fillMaxSize(), contentPadding = padding) {
                items(
                    items = it,
                    key = { cheat -> cheat.id ?: cheat.code },
                ) { cheat ->
                    TerminalMenuRow(
                        title = cheat.name,
                        onClick = { onCheatClick(cheat) },
                        // Cheat can always be edited even if it's not valid
                        menu = listOf(
                            TerminalMenuItem(stringResource(R.string.edit)) { cheatFormDialogState = CheatFormDialogState.EditCheat(cheat) },
                            TerminalMenuItem(stringResource(R.string.delete)) { onDeleteCheatClick(cheat) },
                        ),
                        summary = cheat.description?.takeIf(String::isNotBlank),
                        end = TerminalRowEnd.Toggle(cheat.enabled),
                    )
                }
            }
        }
    }

    CheatFormDialog(
        state = cheatFormDialogState,
        isGbaCode = isGbaGame,
        onDismiss = { cheatFormDialogState = CheatFormDialogState.Hidden },
        onSaveCheat = {
            val dialogState = cheatFormDialogState
            if (dialogState == CheatFormDialogState.NewCheat) {
                onAddNewCheat(it)
            } else if (dialogState is CheatFormDialogState.EditCheat) {
                onUpdateCheat(dialogState.cheat, it)
            }
            cheatFormDialogState = CheatFormDialogState.Hidden
        },
    )
}
