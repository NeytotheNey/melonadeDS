package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.gestures.LocalBringIntoViewSpec
import androidx.compose.foundation.gestures.ScrollableState
import androidx.compose.foundation.gestures.animateScrollBy
import androidx.compose.foundation.gestures.scrollBy
import androidx.compose.foundation.gestures.stopScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.grid.LazyGridState
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.pulltorefresh.PullToRefreshBox
import androidx.compose.material3.pulltorefresh.PullToRefreshState
import androidx.compose.material3.pulltorefresh.rememberPullToRefreshState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.snapshots.Snapshot
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.flow.collectLatest
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.ui.common.PaddedListBringIntoViewSpec
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.libraryControlFocus
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.CellBar
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalMessage
import me.magnum.melonds.ui.common.terminal.TerminalPanel
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalCaps

/** The pull-to-refresh, loading and empty states shared by the views; [content] draws the loaded library, and [messageModifier] is for what stands in its place. */
@OptIn(ExperimentalMaterial3Api::class, ExperimentalFoundationApi::class)
@Composable
internal fun RomLibraryContainer(
    modifier: Modifier,
    roms: List<Rom>?,
    isRefreshing: Boolean,
    onRefresh: () -> Unit,
    contentPadding: PaddingValues,
    messageModifier: Modifier,
    emptyMessage: String,
    onShowAll: (() -> Unit)?,
    content: @Composable (List<Rom>) -> Unit,
) {
    val pullState = rememberPullToRefreshState()
    PullToRefreshBox(
        modifier = modifier,
        isRefreshing = isRefreshing,
        onRefresh = onRefresh,
        state = pullState,
        indicator = {
            // An empty library says it with the big word
            if (!isRefreshing || !roms.isNullOrEmpty()) {
                RefreshIndicator(pullState, isRefreshing, Modifier.align(Alignment.TopCenter).padding(top = contentPadding.calculateTopPadding()))
            }
        },
    ) {
        val fill = Modifier.fillMaxSize().padding(contentPadding).consumeWindowInsets(contentPadding).then(messageModifier).padding(horizontal = 20.dp)
        when {
            roms == null -> Box(Modifier.fillMaxSize())
            roms.isEmpty() && isRefreshing -> TerminalMessage(stringResource(R.string.terminal_library_scanning), message = null, fill)
            roms.isEmpty() -> TerminalMessage(stringResource(R.string.terminal_library_no_games), emptyMessage, fill) {
                onShowAll?.let { ShowAllButton(it) }
            }
            else -> {
                val density = LocalDensity.current
                val bringIntoViewSpec = remember(density, contentPadding) {
                    with(density) {
                        PaddedListBringIntoViewSpec(
                            leadingPadding = contentPadding.calculateTopPadding().toPx(),
                            trailingPadding = contentPadding.calculateBottomPadding().toPx(),
                        )
                    }
                }

                // A focused row would otherwise be allowed to stop at the very edge, against the controls or the hints
                CompositionLocalProvider(LocalBringIntoViewSpec provides bringIntoViewSpec) {
                    content(roms)
                }
            }
        }
    }
}

private const val PULL_CELLS = 8
private val INDICATOR_WIDTH = 160.dp
private val INDICATOR_DROP = 24.dp

/** A box that comes down with a pull, its cells filling up to the refresh, and stays with a word while a scan runs. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun RefreshIndicator(state: PullToRefreshState, isRefreshing: Boolean, modifier: Modifier) {
    val isShown by remember(state, isRefreshing) { derivedStateOf { isRefreshing || state.distanceFraction > 0f } }
    if (!isShown) return
    val lit by remember(state, isRefreshing) { derivedStateOf { if (isRefreshing) PULL_CELLS else (state.distanceFraction * PULL_CELLS).toInt().coerceIn(0, PULL_CELLS) } }
    val colors = TerminalTheme.colors
    TerminalPanel(
        modifier
            .testTag("library_refreshing")
            .offset { IntOffset(0, (state.distanceFraction.coerceIn(0f, 1f) * INDICATOR_DROP.toPx()).toInt()) }
            .width(INDICATOR_WIDTH)
            .semantics { liveRegion = LiveRegionMode.Polite },
        fill = colors.ground,
        border = colors.segmentLine,
    ) {
        Column(Modifier.fillMaxWidth().padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            val text = stringResource(if (isRefreshing) R.string.terminal_library_scanning else R.string.terminal_library_refresh)
            TerminalText(text.terminalCaps(), style = TerminalTheme.typography.mono13.spaced(), color = colors.ink, maxLines = 1)
            CellBar(lit, PULL_CELLS, colors.selected, height = 6.dp)
        }
    }
}

/** Shows a view from its start when [resultsKey] changes and keeps it there as [items] change; [resultsKey] must fit in a Bundle, as it is saved with the scroll position. */
@Composable
internal fun KeepAtTop(resultsKey: Any?, items: Any, isAtTop: () -> Boolean, showTop: () -> Unit) {
    val wasAtTop = remember(items) { Snapshot.withoutReadObservation(isAtTop) }
    val shownKey = rememberSaveable { mutableStateOf(resultsKey) }
    // Applied before the new items are laid out, so the old position never shows
    DisposableEffect(items, resultsKey) {
        if (wasAtTop || shownKey.value != resultsKey) {
            showTop()
        }
        shownKey.value = resultsKey
        onDispose { }
    }
}

/** Where a game in sight is along the way that its view scrolls. */
internal class PlacedGame(val index: Int, val offset: Int, val size: Int)

/** The [games] in sight between [start] and [end], of which the padding takes what is after [contentEnd]. */
internal class GamesLayout(val games: List<PlacedGame>, val start: Int, val end: Int, val contentEnd: Int, val spacing: Int)

/** Scrolls a list or a grid of games in the same way. */
internal class GameScroller(state: ScrollableState, val layout: () -> GamesLayout, val scrollToGame: suspend (index: Int, scrollOffset: Int) -> Unit) : ScrollableState by state

@Composable
internal fun rememberGameScroller(state: LazyListState): GameScroller = remember(state) {
    val layout = {
        with(state.layoutInfo) {
            GamesLayout(visibleItemsInfo.map { PlacedGame(it.index, it.offset, it.size) }, viewportStartOffset, viewportEndOffset, viewportEndOffset - afterContentPadding, mainAxisItemSpacing)
        }
    }
    GameScroller(state, layout, state::scrollToItem)
}

/** The same for a grid that scrolls up and down. */
@Composable
internal fun rememberGameScroller(state: LazyGridState): GameScroller = remember(state) {
    val layout = {
        with(state.layoutInfo) {
            GamesLayout(visibleItemsInfo.map { PlacedGame(it.index, it.offset.y, it.size.height) }, viewportStartOffset, viewportEndOffset, viewportEndOffset - afterContentPadding, mainAxisItemSpacing)
        }
    }
    GameScroller(state, layout, state::scrollToItem)
}

/** Scrolls to the selected game when that, its place, the [margin] or the [columns] change, and to the game that is to take the focus, whose tile has to be there first; the [margin] px around it stay in view too. */
@Composable
internal fun KeepSelectedInView(scroller: GameScroller, page: LibraryPage, selectedKey: () -> String?, margin: Int = 0, columns: Int = 1) {
    val animates = rememberTerminalMotion().wipes
    // Saved with the scroll position, so that a tab comes back the way it was left
    val lastPlace = rememberSaveable { mutableStateOf("") }
    val libraryFocus = LocalLibraryFocus.current
    val inputModeManager = LocalInputModeManager.current
    LaunchedEffect(scroller, page, selectedKey, margin, columns, animates, libraryFocus) {
        var isFirst = true
        snapshotFlow(selectedKey).collectLatest { key ->
            val index = key?.let(page::indexOf) ?: -1
            // Compose scrolls to a game that takes the focus, but not to one that kept it and is tapped again
            val isFocusMove = !isFirst && libraryFocus?.focusedGame == key && inputModeManager.inputMode == InputMode.Keyboard
            isFirst = false
            if (index >= 0) {
                scrollToNewPlace("$index $key $margin $columns", lastPlace) {
                    if (isFocusMove) scroller.followFocus(index, margin, animates) else scroller.bringWhole(index, margin, animates)
                }
            }
        }
    }
    val wantedGame = libraryFocus?.wantedGame
    LaunchedEffect(wantedGame, page) {
        val index = wantedGame?.let { page.indexOf(it.key) } ?: -1
        if (index >= 0) {
            scroller.bringWhole(index, margin, animates = false)
        }
    }
}

/** Runs [scroll] unless [last] is already [place]; one that is cut short leaves no place, as the list then stands anywhere. */
internal suspend fun scrollToNewPlace(place: String, last: MutableState<String>, scroll: suspend () -> Unit) {
    if (place == last.value) return
    last.value = ""
    scroll()
    last.value = place
}

/** Shows part of the item at [index] at once and leaves the rest to Compose's animation, or shows it whole without one; the focus would move the wrong way from an item too far out of sight. */
private suspend fun GameScroller.followFocus(index: Int, margin: Int, animates: Boolean) {
    if (!animates) stopScroll()
    val game = showEdge(index) ?: return
    val distance = distanceToWhole(game.offset, game.size, layout().contentEnd, margin)
    dispatchRawDelta((if (animates) distanceToCatchUp(distance, game.size) else distance).toFloat())
}

/** Scrolls at once until the edge of the item at [index] is in sight, so that its tile is there, and gives its place. */
internal fun GameScroller.showEdge(index: Int): PlacedGame? {
    while (true) {
        val layout = layout()
        val first = layout.games.firstOrNull() ?: return null
        val last = layout.games.last()
        layout.games.firstOrNull { it.index == index }?.let { return it }
        // Just enough for one more item, as the sizes of those out of sight aren't known
        val step = if (index < first.index) {
            (first.offset - layout.spacing - layout.start - 1).coerceAtMost(-1)
        } else {
            (last.offset + last.size + layout.spacing - layout.end + 1).coerceAtLeast(1)
        }
        if (dispatchRawDelta(step.toFloat()) == 0f) return null
    }
}

/** The part of the [distance] to an item that can't wait for the animation, so that a quarter of its [size] is always in sight. */
internal fun distanceToCatchUp(distance: Int, size: Int): Int {
    val rest = size * 3 / 4
    return distance - distance.coerceIn(-rest, rest)
}

/** Scrolls no further than it takes to show all of the item at [index] with [margin] px around it; one out of sight comes at once. */
private suspend fun GameScroller.bringWhole(index: Int, margin: Int, animates: Boolean) {
    val layout = layout()
    val item = layout.games.firstOrNull { it.index == index }
    if (item == null) {
        scrollToGame(index, -margin)
        return
    }
    val distance = distanceToWhole(item.offset, item.size, layout.contentEnd, margin).toFloat()
    if (distance == 0f) return
    if (animates) animateScrollBy(distance) else scrollBy(distance)
}

/** How far to scroll for an item to lie whole, with [margin] around it, between the start of a list's content, which offsets go from, and [contentEnd]. */
internal fun distanceToWhole(offset: Int, size: Int, contentEnd: Int, margin: Int): Int = when {
    offset < margin -> offset - margin
    offset + size + margin > contentEnd -> offset + size + margin - contentEnd
    else -> 0
}

/** Takes back what hides the games when a filter is the reason. */
@Composable
private fun ShowAllButton(onShowAll: () -> Unit) {
    val libraryFocus = LocalLibraryFocus.current
    val focus = rememberPixelFocus()
    TerminalBoxButton(
        text = stringResource(R.string.rom_library_show_all),
        onClick = onShowAll,
        modifier = (libraryFocus?.let { Modifier.libraryControlFocus(it.showAllFocusRequester) } ?: Modifier).then(focus.modifier),
        focused = focus.showsRing,
    )
    LaunchedEffect(libraryFocus) {
        libraryFocus?.onShowAllShown()
    }
}
