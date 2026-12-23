package me.magnum.melonds.ui.cheats.ui

import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.SnackbarHostState
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.CheatFolder
import me.magnum.melonds.ui.cheats.model.CheatsScreenUiState
import me.magnum.melonds.ui.common.TerminalMenuRow
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.TerminalPageAction
import me.magnum.melonds.ui.common.component.dialog.TextInputDialog
import me.magnum.melonds.ui.common.component.dialog.rememberTextInputDialogState
import me.magnum.melonds.ui.common.terminal.TerminalMenuItem

/** The cheat folders of a game; [onImportCheatFile] is null for a game that reads no cheat files. */
@Composable
fun FolderListScreen(
    gameName: String?,
    folders: CheatsScreenUiState<List<CheatFolder>>,
    snackbarHostState: SnackbarHostState,
    onFolderClick: (CheatFolder) -> Unit,
    onAddFolder: (String) -> Unit,
    onDeleteFolderClick: (CheatFolder) -> Unit,
    onImportCheatFile: (() -> Unit)?,
    onEnabledCheatsClick: () -> Unit,
    onBackClick: () -> Unit,
) {
    val newFolderDialogState = rememberTextInputDialogState()
    val defaultName = stringResource(R.string.cheat_folder_default_name)
    TerminalPage(
        title = stringResource(R.string.cheats),
        onBack = onBackClick,
        subtitle = gameName,
        snackbarHostState = snackbarHostState,
        actions = {
            if (folders is CheatsScreenUiState.Ready) {
                TerminalPageAction(
                    stringResource(R.string.add_cheat_folder),
                    onClick = {
                        // Typing replaces the suggested name instead of adding to it
                        newFolderDialogState.show(initialText = defaultName, highlightInitialText = true, onConfirm = { onAddFolder(it) })
                    },
                )
            }
            if (onImportCheatFile != null) TerminalPageAction(stringResource(R.string.import_gba_cheat_file), onImportCheatFile)
            TerminalPageAction(stringResource(R.string.enabled_cheats), onEnabledCheatsClick)
        },
    ) { padding ->
        CheatsContent(folders, isEmpty = { it.isEmpty() }, emptyMessage = stringResource(R.string.no_cheats_found), padding) {
            LazyColumn(Modifier.fillMaxSize(), contentPadding = padding) {
                items(it) { folder ->
                    TerminalMenuRow(
                        title = folder.name,
                        onClick = { onFolderClick(folder) },
                        menu = listOf(TerminalMenuItem(stringResource(R.string.delete)) { onDeleteFolderClick(folder) }),
                    )
                }
            }
        }
    }

    TextInputDialog(
        title = stringResource(R.string.add_cheat_folder),
        dialogState = newFolderDialogState,
    )
}
