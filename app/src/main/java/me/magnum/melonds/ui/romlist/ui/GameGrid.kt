package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.grid.rememberLazyGridState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEvent
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import coil.size.Scale
import me.magnum.melonds.domain.model.rom.GameCover
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.component.romlist.FramedCover
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.GameEmblem
import me.magnum.melonds.ui.common.component.romlist.LibraryFocus
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.component.romlist.rememberCover
import me.magnum.melonds.ui.common.component.romlist.rememberReturningFocusRequester
import me.magnum.melonds.ui.common.component.romlist.rememberTint
import me.magnum.melonds.ui.common.component.romlist.reportsRomFocus
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalBox

private val MIN_TILE = 100.dp
private val WIDE_GAP = 20.dp
private val TALL_GAP = 12.dp

/** The room over the first row and under the last one, where the brackets around a tile go. */
internal val GRID_EDGE = 10.dp

private val BRACKET_LINE = 3.dp
private val BRACKET_GAP = 2.dp
private val BRACKET_ARM = 18.dp

/** How far the brackets reach out of a tile. */
internal val BRACKET_REACH = BRACKET_GAP + BRACKET_LINE

/** The games of [page] as square covers in columns, with brackets around the one of [selectedKey], which stays in view. */
@Composable
internal fun GameGrid(
    page: LibraryPage,
    selectedKey: () -> String?,
    metadata: RomMetadataSnapshot,
    art: GameArtSource,
    actions: GameActions,
    sizes: LibrarySizes,
    contentPadding: PaddingValues,
    resultsKey: Any?,
    onFastScroll: (GameScroller) -> Unit,
    modifier: Modifier = Modifier,
) {
    val roms = page.roms.orEmpty()
    val gridState = rememberLazyGridState()
    val scroller = rememberGameScroller(gridState)
    val moves = rememberTerminalMotion().wipes
    val libraryFocus = LocalLibraryFocus.current
    val layoutDirection = LocalLayoutDirection.current
    KeepAtTop(resultsKey, roms, { gridState.firstVisibleItemIndex == 0 && gridState.firstVisibleItemScrollOffset == 0 }) { gridState.requestScrollToItem(0) }
    BoxWithConstraints(modifier.fillMaxSize()) {
        val gap = if (sizes.isWide) WIDE_GAP else TALL_GAP
        val width = maxWidth - contentPadding.calculateStartPadding(layoutDirection) - contentPadding.calculateEndPadding(layoutDirection)
        val columns = gridColumns(width, gap)
        val tile = (width - gap * (columns - 1)) / columns
        KeepSelectedInView(scroller, page, selectedKey, columns = columns)
        LazyVerticalGrid(
            columns = GridCells.Fixed(columns),
            modifier = Modifier
                .fillMaxSize()
                .testTag("library_grid")
                .tellsFastScroll(scroller, onFastScroll)
                // Compose looks for the next tile by its bounds, which finds the wrong column in a row that isn't there yet
                .onKeyEvent { event -> libraryFocus != null && moveInGrid(event, page, columns, layoutDirection == LayoutDirection.Rtl, scroller, libraryFocus) },
            state = gridState,
            contentPadding = contentPadding,
            verticalArrangement = Arrangement.spacedBy(gap),
            horizontalArrangement = Arrangement.spacedBy(gap),
        ) {
            items(roms, key = { it.focusKey }) { rom ->
                val key = rom.focusKey
                val romMetadata = metadata.metadataFor(rom)
                // Only the tiles that change recompose
                val isSelected by remember(key, selectedKey) { derivedStateOf { selectedKey() == key } }
                GameTile(
                    rom = rom,
                    title = romMetadata.displayTitle(rom),
                    cover = romMetadata.cover,
                    isSelected = isSelected,
                    art = art,
                    actions = actions,
                    size = tile,
                    modifier = if (moves) Modifier.animateItem() else Modifier,
                )
            }
        }
    }
}

/** How many tiles fit side by side into [width] with [gap] between them. */
internal fun gridColumns(width: Dp, gap: Dp): Int = ((width + gap) / (MIN_TILE + gap)).toInt().coerceAtLeast(1)

/** The place [step] columns on from [index] in the same row of [count] games in [columns], or null past the row's ends. */
internal fun placeInRow(index: Int, step: Int, count: Int, columns: Int): Int? {
    val place = index + step
    return place.takeIf { index % columns + step in 0 until columns && place < count }
}

/** The place [step] rows on from [index] among [count] games in [columns], the last one where a short last row ends before that column, or null past the first and the last row. */
internal fun placeInColumn(index: Int, step: Int, count: Int, columns: Int): Int? {
    val row = index / columns + step
    return if (row in 0..(count - 1) / columns) (index + step * columns).coerceAtMost(count - 1) else null
}

/** Moves the focus by one tile for a direction [event]; up and down past the rows are left to Compose, which goes to what is over or under the grid. */
private fun moveInGrid(event: KeyEvent, page: LibraryPage, columns: Int, isRtl: Boolean, scroller: GameScroller, libraryFocus: LibraryFocus): Boolean {
    if (event.type != KeyEventType.KeyDown) return false
    val roms = page.roms.orEmpty()
    val index = libraryFocus.focusedGame?.let(page::indexOf) ?: -1
    if (index < 0) return false
    val isSideways = event.key == Key.DirectionLeft || event.key == Key.DirectionRight
    val place = when (event.key) {
        Key.DirectionUp -> placeInColumn(index, -1, roms.size, columns)
        Key.DirectionDown -> placeInColumn(index, 1, roms.size, columns)
        Key.DirectionLeft -> placeInRow(index, if (isRtl) 1 else -1, roms.size, columns)
        Key.DirectionRight -> placeInRow(index, if (isRtl) -1 else 1, roms.size, columns)
        else -> null
    } ?: return isSideways
    // Only a tile in sight can take the focus
    return scroller.showEdge(place) != null && libraryFocus.focusGameNow(roms[place].focusKey)
}

/** The cover of [rom], or without one its emblem in its tint, filling a square of [size]. */
@Composable
private fun GameTile(rom: Rom, title: String, cover: GameCover?, isSelected: Boolean, art: GameArtSource, actions: GameActions, size: Dp, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val tint = rememberTint(rom, art, if (colors.dark) colors.dim else colors.ground)
    val ink = if (colors.dark) tint.value else colors.ink
    Box(
        modifier
            .aspectRatio(1f)
            .reportsRomFocus(rom)
            .focusRequester(rememberReturningFocusRequester(rom))
            .drawBehind { if (isSelected) drawBrackets(colors.rowBar) }
            .gameButton(rom, title, isSelected, actions),
    ) {
        val picture = rememberCover(cover, DpSize(size, size), Scale.FILL)
        if (picture != null) {
            FramedCover(picture, ink, borderWidth = 1.dp, Modifier.fillMaxSize())
        } else {
            GameEmblem(rom, title, art, ink, Modifier.fillMaxSize().terminalBox(if (colors.dark) colors.ground else tint.value, border = ink))
        }
    }
}

/** Four corners just outside the bounds, which keep their size. */
private fun DrawScope.drawBrackets(color: Color) {
    val line = linePx(BRACKET_LINE)
    val arm = linePx(BRACKET_ARM)
    val reach = linePx(BRACKET_GAP) + line
    for (isEnd in listOf(false, true)) for (isBottom in listOf(false, true)) {
        fun corner(width: Float, height: Float) = Offset(
            x = if (isEnd) size.width + reach - width else -reach,
            y = if (isBottom) size.height + reach - height else -reach,
        )
        drawRect(color, corner(arm, line), Size(arm, line))
        drawRect(color, corner(line, arm), Size(line, arm))
    }
}
