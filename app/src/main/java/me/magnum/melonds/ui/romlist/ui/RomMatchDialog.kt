package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import coil.compose.AsyncImage
import me.magnum.melonds.R
import me.magnum.melonds.impl.retroachievements.RAGameListCache
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalDashedDivider
import me.magnum.melonds.ui.romlist.RomMatchViewModel.GameListState
import me.magnum.rcheevosapi.RAWebApi
import me.magnum.rcheevosapi.model.RAGameListEntry

/** Full-screen search of RetroAchievements' games of the ROM's system, to pick the one a ROM should show. */
@Composable
fun RomMatchDialog(
    isChange: Boolean,
    query: String,
    gameList: GameListState,
    results: List<RAGameListEntry>?,
    onQueryChange: (String) -> Unit,
    onPick: (RAGameListEntry) -> Unit,
    onDismissRequest: () -> Unit,
) {
    Dialog(
        onDismissRequest = onDismissRequest,
        properties = DialogProperties(usePlatformDefaultWidth = false, decorFitsSystemWindows = false),
    ) {
        val colors = TerminalTheme.colors
        val keyboardController = LocalSoftwareKeyboardController.current
        Column(
            Modifier.fillMaxSize().background(colors.ground).safeDrawingPadding().padding(horizontal = 12.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
                TerminalText(
                    stringResource(if (isChange) R.string.rom_match_change else R.string.rom_match_fix),
                    Modifier.weight(1f).semantics { heading() },
                    TerminalTheme.typography.heading,
                    colors.ink,
                    maxLines = 1,
                )
                val closeFocus = rememberPixelFocus()
                TerminalBoxButton(stringResource(R.string.close), onDismissRequest, closeFocus.modifier, focused = closeFocus.showsRing, compact = true)
            }
            TerminalSearchField(
                query = query,
                hint = stringResource(R.string.rom_match_search_hint),
                onQueryChange = onQueryChange,
                onSearch = { keyboardController?.hide() },
                modifier = Modifier.fillMaxWidth(),
                enabled = gameList is GameListState.Loaded,
            )
            when (gameList) {
                GameListState.Loading -> CenteredMessage(stringResource(R.string.rom_match_loading))
                GameListState.NoKey -> CenteredMessage(stringResource(R.string.rom_sheet_note_no_key))
                GameListState.KeyRejected -> CenteredMessage(stringResource(R.string.ra_web_api_key_test_rejected))
                GameListState.Failed -> CenteredMessage(stringResource(R.string.ra_web_api_key_test_failed))
                // Nothing while searching, so no result of another query can be tapped
                is GameListState.Loaded -> when {
                    results == null -> Unit
                    results.isEmpty() -> CenteredMessage(stringResource(R.string.rom_match_no_results))
                    else -> GameResults(results, onPick)
                }
            }
        }
    }
}

private val ICON_SIZE = 56.dp
private val ROW_GAP = 16.dp

@Composable
private fun GameResults(results: List<RAGameListEntry>, onPick: (RAGameListEntry) -> Unit) {
    LazyColumn(Modifier.fillMaxSize()) {
        items(results, key = { it.gameId }) { game -> GameResult(game) { onPick(game) } }
    }
}

/** A result with its whole title on two lines, as only the end tells some of a game's sets apart. */
@Composable
private fun GameResult(game: RAGameListEntry, onClick: () -> Unit) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focus.showsRing || pressed
    Row(
        Modifier
            .fillMaxWidth()
            .then(focus.modifier)
            .background(if (active) colors.rowFill else Color.Transparent)
            .terminalDashedDivider(colors.line, ICON_SIZE + ROW_GAP)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .padding(vertical = 10.dp),
        horizontalArrangement = Arrangement.spacedBy(ROW_GAP),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        AsyncImage(modifier = Modifier.size(ICON_SIZE), model = game.imageIcon?.let { RAWebApi.imageUrl(it)?.toString() }, contentDescription = null)
        Column(Modifier.weight(1f).padding(end = ROW_GAP), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            TerminalText(game.title, style = typography.mono14, color = if (active) colors.rowTitle else colors.ink, maxLines = 2)
            TerminalText(stringResource(consoleName(game.consoleId)), style = typography.mono13, color = if (active) colors.rowDetail else colors.dim, maxLines = 1)
        }
    }
}

private fun consoleName(consoleId: Int): Int {
    return when (consoleId) {
        RAGameListCache.CONSOLE_ID_DSI -> R.string.rom_match_console_dsi
        RAGameListCache.CONSOLE_ID_GBA -> R.string.rom_match_console_gba
        else -> R.string.rom_match_console_ds
    }
}

@Composable
private fun CenteredMessage(text: String) {
    Box(Modifier.fillMaxSize().padding(20.dp), contentAlignment = Alignment.Center) {
        TerminalText(text, color = TerminalTheme.colors.dim, textAlign = TextAlign.Center)
    }
}
