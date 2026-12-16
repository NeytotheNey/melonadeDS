package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.RomListTile
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

private val RowGap = 2.dp

/** The library as a list of rows. */
@Composable
fun RomRows(
    modifier: Modifier = Modifier,
    roms: List<Rom>?,
    isRefreshing: Boolean,
    onRefresh: () -> Unit,
    contentPadding: PaddingValues = PaddingValues(0.dp),
    emptyMessage: String = "",
    onShowAll: (() -> Unit)? = null,
    resultsKey: Any? = null,
    onRomClick: (Rom) -> Unit,
    onRomConfigClick: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
    romMetadata: StateFlow<RomMetadataSnapshot>,
) {
    RomLibraryContainer(
        modifier = modifier,
        roms = roms,
        isRefreshing = isRefreshing,
        onRefresh = onRefresh,
        contentPadding = contentPadding,
        emptyMessage = emptyMessage,
        onShowAll = onShowAll,
    ) { loadedRoms ->
        // Stops with the activity, so this costs nothing during a game
        val metadataSnapshot by romMetadata.collectAsStateWithLifecycle()
        val listState = rememberLazyListState()

        KeepAtTop(resultsKey, loadedRoms, { listState.firstVisibleItemIndex == 0 && listState.firstVisibleItemScrollOffset == 0 }) { listState.requestScrollToItem(0) }

        // The tile that's to take the focus back has to be there first, and all of it in view
        val wantedGame = LocalLibraryFocus.current?.wantedGame
        LaunchedEffect(wantedGame, loadedRoms) {
            val index = loadedRoms.indexOfFirst { it.focusKey == wantedGame?.key }
            if (index >= 0) {
                listState.showWholeItem(index)
            }
        }

        LazyColumn(
            modifier = Modifier.fillMaxSize(),
            state = listState,
            contentPadding = contentPadding,
            verticalArrangement = Arrangement.spacedBy(RowGap),
        ) {
            items(
                items = loadedRoms,
                key = { it.uri.toString() },
            ) { rom ->
                RomListTile(
                    modifier = Modifier.animateItem(),
                    rom = rom,
                    title = metadataSnapshot.metadataFor(rom).displayTitle(rom),
                    onClick = { onRomClick(rom) },
                    onConfigClick = { onRomConfigClick(rom) },
                    retrieveTitleIcon = { retrieveRomIcon(rom) },
                )
            }
        }
    }
}

@MelonPreviewSet
@Composable
private fun PreviewRomRows() {
    PixelTheme {
        RomRows(
            modifier = Modifier.fillMaxSize().background(PixelTheme.palette.background),
            roms = PreviewRomLibrary.roms,
            isRefreshing = false,
            onRefresh = { },
            onRomClick = { },
            onRomConfigClick = { },
            retrieveRomIcon = { PreviewRomLibrary.icon },
            romMetadata = PreviewRomLibrary.metadataSnapshot,
        )
    }
}
