package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.gestures.LocalBringIntoViewSpec
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.grid.LazyGridState
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.pulltorefresh.PullToRefreshBox
import androidx.compose.material3.pulltorefresh.PullToRefreshDefaults
import androidx.compose.material3.pulltorefresh.rememberPullToRefreshState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.snapshots.Snapshot
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.ui.common.PaddedListBringIntoViewSpec
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.libraryControlFocus
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.pixelTileCells
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.pixel.touchTargetCells

// Sizes in cells
private const val PAGE_PADDING = 8
private const val TOP_PADDING = 1
private const val BOTTOM_PADDING = 4

/** The space around the library's content, below the controls: [insets] and the pixel page's own margin. */
@Composable
internal fun libraryContentPadding(insets: PaddingValues): PaddingValues {
    val layoutDirection = LocalLayoutDirection.current
    val margin = cellsDp(PAGE_PADDING)
    return PaddingValues(
        start = insets.calculateStartPadding(layoutDirection) + margin,
        top = insets.calculateTopPadding() + cellsDp(TOP_PADDING),
        end = insets.calculateEndPadding(layoutDirection) + margin,
        bottom = insets.calculateBottomPadding() + cellsDp(BOTTOM_PADDING),
    )
}

/** The pull-to-refresh, loading and empty states shared by the three views; [content] draws the loaded library. */
@OptIn(ExperimentalMaterial3Api::class, ExperimentalFoundationApi::class)
@Composable
internal fun RomLibraryContainer(
    modifier: Modifier,
    roms: List<Rom>?,
    isRefreshing: Boolean,
    onRefresh: () -> Unit,
    contentPadding: PaddingValues,
    emptyMessage: String,
    onShowAll: (() -> Unit)?,
    content: @Composable (List<Rom>) -> Unit,
) {
    val pullRefreshState = rememberPullToRefreshState()
    val palette = PixelTheme.palette

    PullToRefreshBox(
        modifier = modifier,
        isRefreshing = isRefreshing,
        onRefresh = onRefresh,
        state = pullRefreshState,
        indicator = {
            PullToRefreshDefaults.Indicator(
                modifier = Modifier.align(Alignment.TopCenter).padding(top = contentPadding.calculateTopPadding()),
                isRefreshing = isRefreshing,
                state = pullRefreshState,
                containerColor = Color(palette.accent.base),
                color = Color(palette.accent.ink),
            )
        },
    ) {
        when {
            roms == null -> Box(Modifier.fillMaxSize())
            roms.isEmpty() && !isRefreshing -> {
                LibraryEmptyMessage(
                    modifier = Modifier.fillMaxSize().padding(contentPadding).consumeWindowInsets(contentPadding),
                    message = emptyMessage,
                    onShowAll = onShowAll,
                )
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

                // A focused tile would otherwise be allowed to stop at the very edge, against the controls or the hints
                CompositionLocalProvider(LocalBringIntoViewSpec provides bringIntoViewSpec) {
                    content(roms)
                }
            }
        }
    }
}

/**
 * Shows a view from its top when [resultsKey] says the player asked for other results, and keeps it there when its [items] change; a list goes by its
 * first item's key instead. [resultsKey] must fit in a Bundle: it is saved with the view's scroll position, so a view that was out of sight while the
 * results changed also comes back at the top.
 */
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

/** Whether an item lies whole between the start of a list's content, which offsets go from, and [contentEnd]. */
internal fun isWholeInContent(offset: Int, size: Int, contentEnd: Int) = offset >= 0 && offset + size <= contentEnd

/** Scrolls to [scrollIndex] unless all of the item at [index] shows. */
internal suspend fun LazyListState.showWholeItem(index: Int, scrollIndex: Int = index) {
    val item = layoutInfo.visibleItemsInfo.firstOrNull { it.index == index }
    if (item == null || !isWholeInContent(item.offset, item.size, layoutInfo.viewportEndOffset - layoutInfo.afterContentPadding)) {
        scrollToItem(scrollIndex)
    }
}

/** Scrolls to the tile's row unless all of it shows. */
internal suspend fun LazyGridState.showWholeItem(index: Int) {
    val item = layoutInfo.visibleItemsInfo.firstOrNull { it.index == index }
    if (item == null || !isWholeInContent(item.offset.y, item.size.height, layoutInfo.viewportEndOffset - layoutInfo.afterContentPadding)) {
        scrollToItem(index)
    }
}

/** Says why there is nothing to show; [onShowAll] takes back what hides the games when a filter is the reason. */
@Composable
internal fun LibraryEmptyMessage(modifier: Modifier, message: String, onShowAll: (() -> Unit)?) {
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(cellsDp(PAGE_PADDING), Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        PixelText(message, textAlign = TextAlign.Center)
        onShowAll?.let {
            val libraryFocus = LocalLibraryFocus.current
            PixelTextButton(stringResource(R.string.rom_library_show_all), it, libraryFocus?.let { focus -> Modifier.libraryControlFocus(focus.showAllFocusRequester) } ?: Modifier)
            LaunchedEffect(libraryFocus) {
                libraryFocus?.onShowAllShown()
            }
        }
    }
}

/** A button as wide as its [text] needs. */
@Composable
internal fun PixelTextButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val focus = rememberPixelFocus()
    PixelButton(onClick, modifier.then(focus.modifier).height(cellsDp(maxOf(touchTargetCells(), pixelTileCells(0, PixelTheme.typography.body)))), focused = focus.showsRing) {
        PixelText(text, Modifier.padding(horizontal = cellsDp(PAGE_PADDING)), maxLines = 1)
    }
}
