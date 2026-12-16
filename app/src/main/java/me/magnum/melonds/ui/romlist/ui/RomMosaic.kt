package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Modifier
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.layout.layout
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.MosaicEyebrow
import me.magnum.melonds.ui.common.component.romlist.RomMosaicTile
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.romlist.LibraryOrderLabel
import me.magnum.melonds.ui.romlist.MosaicBand
import me.magnum.melonds.ui.romlist.MosaicPlacement
import me.magnum.melonds.ui.romlist.MosaicTileSize
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.chooseMosaicSizes
import me.magnum.melonds.ui.romlist.hasTileAtEnd
import me.magnum.melonds.ui.romlist.isWideMosaicGame
import me.magnum.melonds.ui.romlist.mosaicColumnsFor
import me.magnum.melonds.ui.romlist.mosaicSectionLabel
import me.magnum.melonds.ui.romlist.packMosaic
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

private val MosaicGutter = 6.dp
private val MosaicRowHeight = 88.dp

/** The library as a dense mosaic of art tiles (2x2 recent, 2x1 some, 1x1 rest), in bands since a lazy grid cannot span rows. */
@Composable
fun RomMosaic(
    modifier: Modifier = Modifier,
    roms: List<Rom>?,
    isRefreshing: Boolean,
    onRefresh: () -> Unit,
    contentPadding: PaddingValues = PaddingValues(0.dp),
    emptyMessage: String = "",
    onShowAll: (() -> Unit)? = null,
    resultsKey: Any? = null,
    sortingMode: SortingMode,
    sortingOrder: SortingOrder,
    onRomClick: (Rom) -> Unit,
    onRomPlay: (Rom) -> Unit,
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
        val layoutDirection = LocalLayoutDirection.current
        // Stops with the activity, so this costs nothing during a game
        val metadataSnapshot by romMetadata.collectAsStateWithLifecycle()

        BoxWithConstraints(Modifier.fillMaxSize()) {
            val width = maxWidth - contentPadding.calculateStartPadding(layoutDirection) - contentPadding.calculateEndPadding(layoutDirection)
            val columns = mosaicColumnsFor(width.value, MosaicGutter.value)

            val listState = rememberLazyListState()
            val isAtTop by remember { derivedStateOf { listState.firstVisibleItemIndex == 0 && listState.firstVisibleItemScrollOffset == 0 } }

            // New art during a sync must not move tiles under the user, so it repacks only when it would anyway or from the top
            val romsWideByArt = remember(loadedRoms, metadataSnapshot) {
                loadedRoms.filter { metadataSnapshot.metadataFor(it).titleArtFile != null && isWideMosaicGame(it.retroAchievementsHash) }.map { it.uri }.toSet()
            }
            val wideRoms = remember(loadedRoms, columns, if (isAtTop) romsWideByArt else null) { romsWideByArt }
            val bands = remember(loadedRoms, wideRoms, columns) {
                val entries = chooseMosaicSizes(
                    items = loadedRoms,
                    lastPlayedAt = { it.lastPlayed?.time },
                    hasTitleArt = { it.uri in wideRoms },
                )
                packMosaic(entries, columns)
            }
            val sectionLabel = remember(loadedRoms, sortingMode, sortingOrder) {
                mosaicSectionLabel(sortingMode, sortingOrder, loadedRoms.any { it.lastPlayed != null })
            }
            val firstFeaturedRom = bands.firstOrNull()?.tiles?.firstOrNull { it.size == MosaicTileSize.FEATURED }?.item
            val firstBandIndex = if (sectionLabel != null) 1 else 0

            // Packing again changes a tile's band, which the list position goes by, so the position is kept by a tile instead
            var anchorRomUri by rememberSaveable { mutableStateOf<String?>(null) }
            val currentBands by rememberUpdatedState(bands)
            val currentFirstBandIndex by rememberUpdatedState(firstBandIndex)
            LaunchedEffect(listState) {
                // Only while scrolling, since the position in between packing and getting back to the anchor says nothing
                snapshotFlow {
                    if (listState.isScrollInProgress) listState.firstVisibleItemIndex to (listState.firstVisibleItemScrollOffset == 0) else null
                }.collect { position ->
                    position ?: return@collect
                    val (index, isAtItemStart) = position
                    val band = currentBands.getOrNull((index - currentFirstBandIndex).coerceAtLeast(0))
                    anchorRomUri = when {
                        (index == 0 && isAtItemStart) || band == null -> null
                        band.tiles.any { it.item.uri.toString() == anchorRomUri } -> anchorRomUri
                        else -> band.tiles.first().item.uri.toString()
                    }
                }
            }
            KeepAtTop(resultsKey, bands, { isAtTop }) {
                anchorRomUri = null
                listState.requestScrollToItem(0)
            }
            LaunchedEffect(bands) {
                val index = bands.indexOfFirst { band -> band.tiles.any { it.item.uri.toString() == anchorRomUri } }
                if (index >= 0) {
                    listState.scrollToItem(index + firstBandIndex)
                }
            }

            val libraryFocus = LocalLibraryFocus.current
            val wantedGame = libraryFocus?.wantedGame
            // The tile that takes the focus back must exist first, with all of it in view; this runs after the anchor and overrules it.
            LaunchedEffect(wantedGame, bands) {
                val index = bands.indexOfFirst { band -> band.tiles.any { it.item.focusKey == wantedGame?.key } }
                if (index >= 0) {
                    // The section label comes with the first band
                    listState.showWholeItem(index + firstBandIndex, scrollIndex = if (index == 0) 0 else index + firstBandIndex)
                }
            }

            LazyColumn(
                modifier = Modifier.fillMaxSize(),
                state = listState,
                contentPadding = contentPadding,
                verticalArrangement = Arrangement.spacedBy(MosaicGutter),
            ) {
                sectionLabel?.let { label ->
                    item(key = "section-label", contentType = "section-label") {
                        MosaicSectionTitle(label)
                    }
                }
                items(
                    items = bands,
                    key = { it.tiles.first().item.uri.toString() },
                    contentType = { it.rowCount },
                ) { band ->
                    MosaicBandRow(
                        modifier = Modifier,
                        band = band,
                        columns = columns,
                    ) { tile ->
                        val rom = tile.item
                        RomMosaicTile(
                            modifier = Modifier,
                            rom = rom,
                            size = tile.size,
                            eyebrow = when {
                                tile.size != MosaicTileSize.FEATURED -> null
                                rom === firstFeaturedRom -> MosaicEyebrow.CONTINUE
                                else -> MosaicEyebrow.RECENT
                            },
                            upFocusRequester = libraryFocus?.openTabFocusRequester?.takeIf { band === bands.first() && tile.row == 0 },
                            isLastInRow = !hasTileAtEnd(band, tile),
                            onClick = { onRomClick(rom) },
                            onPlayClick = { onRomPlay(rom) },
                            onSettingsClick = { onRomConfigClick(rom) },
                            retrieveTitleIcon = { retrieveRomIcon(rom) },
                            metadata = metadataSnapshot.metadataFor(rom),
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun MosaicSectionTitle(label: LibraryOrderLabel) {
    PixelText(
        text = stringResource(label.label()).uppercase(),
        modifier = Modifier.fillMaxWidth(),
        style = PixelTheme.typography.caps,
        ink = PixelInk(PixelTheme.palette.muted, null),
        maxLines = 1,
    )
}

/** One band: tiles go on the band's own small grid, sized to its cells and gaps. */
@Composable
private fun MosaicBandRow(
    modifier: Modifier,
    band: MosaicBand<Rom>,
    columns: Int,
    tile: @Composable (MosaicPlacement<Rom>) -> Unit,
) {
    Layout(
        modifier = modifier,
        content = {
            band.tiles.forEach {
                key(it.item.uri) {
                    tile(it)
                }
            }
        },
    ) { measurables, constraints ->
        val gutter = MosaicGutter.roundToPx()
        val rowHeight = MosaicRowHeight.roundToPx()
        val width = constraints.maxWidth
        // Worked out from the band's width each time, so that rounding can't add up over the columns and every row ends at the same edge
        fun columnStart(column: Int) = column * (width + gutter) / columns

        val placeables = measurables.mapIndexed { index, measurable ->
            val placement = band.tiles[index]
            val tileWidth = columnStart(placement.column + placement.size.columnSpan) - gutter - columnStart(placement.column)
            val tileHeight = placement.size.rowSpan * rowHeight + (placement.size.rowSpan - 1) * gutter
            measurable.measure(Constraints.fixed(tileWidth, tileHeight))
        }

        layout(width, band.rowCount * rowHeight + (band.rowCount - 1) * gutter) {
            placeables.forEachIndexed { index, placeable ->
                val placement = band.tiles[index]
                placeable.placeRelative(columnStart(placement.column), placement.row * (rowHeight + gutter))
            }
        }
    }
}

@MelonPreviewSet
@Composable
private fun PreviewRomMosaic() {
    PixelTheme {
        RomMosaic(
            modifier = Modifier.fillMaxSize(),
            roms = PreviewRomLibrary.roms,
            isRefreshing = false,
            onRefresh = { },
            sortingMode = SortingMode.RECENTLY_PLAYED,
            sortingOrder = SortingOrder.DESCENDING,
            onRomClick = { },
            onRomPlay = { },
            onRomConfigClick = { },
            retrieveRomIcon = { PreviewRomLibrary.icon },
            romMetadata = PreviewRomLibrary.metadataSnapshot,
        )
    }
}
