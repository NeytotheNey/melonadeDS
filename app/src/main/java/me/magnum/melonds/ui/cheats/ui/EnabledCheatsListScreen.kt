package me.magnum.melonds.ui.cheats.ui

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.material3.SnackbarHostState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.CheatInFolder
import me.magnum.melonds.ui.cheats.model.CheatsScreenUiState
import me.magnum.melonds.ui.common.TerminalMenuRow
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd
import me.magnum.melonds.ui.settings.SettingsGroupLabel

@Composable
fun EnabledCheatsListScreen(
    cheats: CheatsScreenUiState<List<CheatInFolder>>,
    snackbarHostState: SnackbarHostState,
    onCheatClick: (CheatInFolder) -> Unit,
    onBackClick: () -> Unit,
) {
    TerminalPage(stringResource(R.string.enabled_cheats), onBackClick, snackbarHostState = snackbarHostState) { padding ->
        CheatsContent(cheats, isEmpty = { it.isEmpty() }, emptyMessage = stringResource(R.string.no_enabled_cheats_for_rom), padding) {
            val grouped = remember(it) { it.groupedByFolder() }
            LazyColumn(Modifier.fillMaxSize(), contentPadding = padding) {
                itemsIndexed(
                    items = grouped,
                    key = { _, cheat -> cheat.cheat.id ?: cheat.cheat.code },
                ) { index, cheat ->
                    if (cheat.folderName != grouped.getOrNull(index - 1)?.folderName) {
                        Box(Modifier.padding(top = if (index == 0) 0.dp else 12.dp)) { SettingsGroupLabel(cheat.folderName) }
                    }
                    TerminalMenuRow(
                        title = cheat.cheat.name,
                        onClick = { onCheatClick(cheat) },
                        menu = emptyList(),
                        summary = cheat.cheat.description?.takeIf(String::isNotBlank),
                        end = TerminalRowEnd.Toggle(cheat.cheat.enabled),
                    )
                }
            }
        }
    }
}

/** The cheats folder by folder, in the order the folders first appear, as a cheat enabled in this session comes last whatever its folder. */
internal fun List<CheatInFolder>.groupedByFolder(): List<CheatInFolder> = groupBy { it.folderName }.values.flatten()
