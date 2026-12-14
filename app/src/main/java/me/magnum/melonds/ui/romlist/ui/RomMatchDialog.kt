package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import coil.compose.AsyncImage
import me.magnum.melonds.R
import me.magnum.melonds.impl.retroachievements.RAGameListCache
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
        Surface(modifier = Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.surface) {
            Column(Modifier.safeDrawingPadding()) {
                Row(
                    modifier = Modifier.fillMaxWidth().padding(start = 4.dp, end = 16.dp, top = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    IconButton(onClick = onDismissRequest) {
                        Icon(Icons.Default.Close, contentDescription = stringResource(R.string.close))
                    }
                    Text(
                        text = stringResource(if (isChange) R.string.rom_match_change else R.string.rom_match_fix),
                        style = MaterialTheme.typography.titleLarge,
                    )
                }
                OutlinedTextField(
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
                    value = query,
                    onValueChange = onQueryChange,
                    placeholder = { Text(stringResource(R.string.rom_match_search_hint)) },
                    singleLine = true,
                    enabled = gameList is GameListState.Loaded,
                )
                when (gameList) {
                    GameListState.Loading -> CenteredMessage(stringResource(R.string.rom_match_loading), showProgress = true)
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
}

@Composable
private fun GameResults(results: List<RAGameListEntry>, onPick: (RAGameListEntry) -> Unit) {
    LazyColumn(Modifier.fillMaxSize()) {
        items(results, key = { it.gameId }) { game ->
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clickable { onPick(game) }
                    .padding(horizontal = 16.dp, vertical = 10.dp),
                horizontalArrangement = Arrangement.spacedBy(16.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                AsyncImage(
                    modifier = Modifier.size(48.dp).clip(RoundedCornerShape(8.dp)),
                    model = game.imageIcon?.let { RAWebApi.imageUrl(it)?.toString() },
                    contentDescription = null,
                )
                Column(Modifier.weight(1f)) {
                    Text(text = game.title, style = MaterialTheme.typography.bodyLarge, maxLines = 2, overflow = TextOverflow.Ellipsis)
                    Text(
                        text = stringResource(consoleName(game.consoleId)),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
            HorizontalDivider()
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
private fun CenteredMessage(text: String, showProgress: Boolean = false) {
    Box(Modifier.fillMaxSize().padding(32.dp), contentAlignment = Alignment.Center) {
        Column(horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(16.dp)) {
            if (showProgress) {
                CircularProgressIndicator()
            }
            Text(text = text, textAlign = TextAlign.Center, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}
