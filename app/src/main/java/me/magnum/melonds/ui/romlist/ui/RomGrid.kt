package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.grid.rememberLazyGridState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.RomGridTile
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cartridgeScale
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

/** Narrow enough for three columns on a phone, the Fold's cover screen included, and more as the window widens. */
private val GridMinTileWidth = 100.dp
private val GridMinTileWidthShort = 120.dp
private val GridGap = 4.dp
/** The space between a row's names and the cartridges of the next row, in cells. */
private const val GRID_ROW_GAP = 5
/** Below this height, as on a landscape phone or a handheld's lower screen, columns are wider. */
private val ShortScreenHeight = 480.dp

/** The library as cartridges with the games' art on their labels; columns adapt to the width, cartridges to the columns. */
@Composable
fun RomGrid(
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
    cachedRomIcon: (Rom) -> RomIcon?,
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
        val gridState = rememberLazyGridState()

        KeepAtTop(resultsKey, loadedRoms, { gridState.firstVisibleItemIndex == 0 && gridState.firstVisibleItemScrollOffset == 0 }) { gridState.requestScrollToItem(0) }

        // The tile that's to take the focus back has to be there first, and all of it in view
        val wantedGame = LocalLibraryFocus.current?.wantedGame
        LaunchedEffect(wantedGame, loadedRoms) {
            val index = loadedRoms.indexOfFirst { it.focusKey == wantedGame?.key }
            if (index >= 0) {
                gridState.showWholeItem(index)
            }
        }

        val isShortScreen = LocalWindowInfo.current.containerDpSize.height < ShortScreenHeight
        val layoutDirection = LocalLayoutDirection.current
        BoxWithConstraints(Modifier.fillMaxSize()) {
            val width = maxWidth - contentPadding.calculateStartPadding(layoutDirection) - contentPadding.calculateEndPadding(layoutDirection)
            val minTileWidth = if (isShortScreen) GridMinTileWidthShort else GridMinTileWidth
            val columns = ((width + GridGap) / (minTileWidth + GridGap)).toInt().coerceAtLeast(1)
            // The grid rounds the padding and the gap to whole pixels and gives the narrowest column the rounded-down share; the cartridges fit that one
            val scale = with(LocalDensity.current) {
                val gridPx = constraints.maxWidth - contentPadding.calculateStartPadding(layoutDirection).roundToPx() - contentPadding.calculateEndPadding(layoutDirection).roundToPx()
                cartridgeScale((gridPx - GridGap.roundToPx() * (columns - 1)) / columns)
            }

            LazyVerticalGrid(
                modifier = Modifier.fillMaxSize(),
                state = gridState,
                columns = GridCells.Fixed(columns),
                contentPadding = contentPadding,
                horizontalArrangement = Arrangement.spacedBy(GridGap),
                verticalArrangement = Arrangement.spacedBy(cellsDp(GRID_ROW_GAP)),
            ) {
                items(
                    items = loadedRoms,
                    key = { it.uri.toString() },
                ) { rom ->
                    RomGridTile(
                        modifier = Modifier.animateItem(),
                        rom = rom,
                        scale = scale,
                        onClick = { onRomClick(rom) },
                        onLongClick = { onRomConfigClick(rom) },
                        retrieveTitleIcon = { retrieveRomIcon(rom) },
                        metadata = metadataSnapshot.metadataFor(rom),
                        cachedTitleIcon = { cachedRomIcon(rom) },
                    )
                }
            }
        }
    }
}

@MelonPreviewSet
@Composable
private fun PreviewRomGrid() {
    PixelTheme {
        RomGrid(
            modifier = Modifier.fillMaxSize(),
            roms = PreviewRomLibrary.roms,
            isRefreshing = false,
            onRefresh = { },
            onRomClick = { },
            onRomConfigClick = { },
            retrieveRomIcon = { PreviewRomLibrary.icon },
            cachedRomIcon = { null },
            romMetadata = PreviewRomLibrary.metadataSnapshot,
        )
    }
}
