package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.RomListTile
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.ui.preview.LibraryPreviewTheme
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

/** The library as a list of rows, with the one of [selectedKey] marked and in view. */
@Composable
internal fun RomRows(
    page: LibraryPage,
    selectedKey: () -> String?,
    metadata: RomMetadataSnapshot,
    art: GameArtSource,
    actions: GameActions,
    contentPadding: PaddingValues,
    resultsKey: Any?,
    onFastScroll: (GameScroller) -> Unit,
    modifier: Modifier = Modifier,
) {
    val roms = page.roms.orEmpty()
    val listState = rememberLazyListState()
    val moves = rememberTerminalMotion().wipes
    KeepAtTop(resultsKey, roms, { listState.firstVisibleItemIndex == 0 && listState.firstVisibleItemScrollOffset == 0 }) { listState.requestScrollToItem(0) }
    val scroller = rememberGameScroller(listState)
    KeepSelectedInView(scroller, page, selectedKey)
    LazyColumn(modifier.fillMaxSize().tellsFastScroll(scroller, onFastScroll), state = listState, contentPadding = contentPadding) {
        items(roms, key = { it.focusKey }) { rom ->
            val key = rom.focusKey
            val romMetadata = metadata.metadataFor(rom)
            // Only the rows that change recompose
            val isSelected by remember(key, selectedKey) { derivedStateOf { selectedKey() == key } }
            RomListTile(
                rom = rom,
                title = romMetadata.displayTitle(rom),
                cover = romMetadata.cover,
                isSelected = isSelected,
                art = art,
                onClick = { actions.onTap(rom) },
                onConfigClick = { actions.onSettings(rom) },
                modifier = if (moves) Modifier.animateItem() else Modifier,
            )
        }
    }
}

@MelonPreviewSet
@Composable
private fun PreviewRomRows() {
    LibraryPreviewTheme {
        RomRows(
            page = LibraryPage(LibraryTab.ALL, hasRomsBeforeFilter = true, PreviewRomLibrary.roms),
            selectedKey = { PreviewRomLibrary.roms[2].focusKey },
            metadata = RomMetadataSnapshot.EMPTY,
            art = GameArtSource.Preview,
            actions = GameActions({}, {}),
            contentPadding = PaddingValues(horizontal = 12.dp),
            resultsKey = null,
            onFastScroll = {},
            modifier = Modifier.background(TerminalTheme.colors.ground),
        )
    }
}
