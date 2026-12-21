package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.focusGroup
import androidx.compose.foundation.interaction.DragInteraction
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.res.stringResource
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import me.magnum.melonds.ui.romlist.libraryEmptyReason
import me.magnum.melonds.ui.romlist.offersShowAll

/** The games of one [tab], null while they load; [hasRomsBeforeFilter] says whether the filter had any to choose from. */
internal class LibraryPage(val tab: LibraryTab, val hasRomsBeforeFilter: Boolean, val roms: List<Rom>?)

/** The tabs' [pages] side by side in a pager, each in [viewMode]; a swipe opens its tab as a tap would, and keys stop at the open page's edges. */
@Composable
internal fun LibraryContent(
    modifier: Modifier,
    viewMode: RomListViewMode,
    pages: List<LibraryPage>,
    openTab: LibraryTab,
    onTabChange: (LibraryTab) -> Unit,
    isRefreshing: Boolean,
    onRefresh: () -> Unit,
    contentPadding: PaddingValues,
    filter: RomLibraryFilter,
    isSearching: Boolean,
    onShowAll: () -> Unit,
    resultsKey: Any,
    onRomClick: (Rom) -> Unit,
    onRomConfigClick: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
    cachedRomIcon: (Rom) -> RomIcon?,
    romMetadata: StateFlow<RomMetadataSnapshot>,
) {
    val libraryFocus = LocalLibraryFocus.current
    Box(
        modifier
            .focusProperties {
                onExit = {
                    when (requestedFocusDirection) {
                        FocusDirection.Left, FocusDirection.Right -> cancelFocusChange()
                        FocusDirection.Up -> libraryFocus?.openTabFocusRequester?.requestFocus()
                        else -> {}
                    }
                }
            }
            .focusGroup(),
    ) {
        val pagerState = rememberPagerState(openTab.ordinal) { pages.size }
        val openPage = openTab.ordinal
        val pageFocusRequesters = remember { List(pages.size) { FocusRequester() } }
        // The page that holds the focus, or -1
        var focusedPage by remember { mutableIntStateOf(-1) }
        // The closed page's tiles may keep the focus while the pager moves away, and no longer tell of it, so the open page's tile can take it
        DisposableEffect(openTab, viewMode) {
            libraryFocus?.focusedGame?.let { libraryFocus.onGameFocusChanged(it, hasFocus = false) }
            onDispose { }
        }
        // A new open page: the focus leaves the closed page for the open tab until the open page's tile takes it, and the pager moves to the open page, also from part way
        LaunchedEffect(openTab) {
            if (focusedPage != -1 && focusedPage != openPage) {
                libraryFocus?.restOnOpenTab()
            }
            pagerState.animateScrollToPage(openPage)
        }
        val currentOpenPage by rememberUpdatedState(openPage)
        val currentOnTabChange by rememberUpdatedState(onTabChange)
        LaunchedEffect(pagerState) {
            // When the pager stops, a drag since it last stopped opens the tab it stopped on; anything else leaves the pager on the open tab
            var isDragged = false
            launch {
                pagerState.interactionSource.interactions.collect { if (it is DragInteraction.Start) isDragged = true }
            }
            snapshotFlow { pagerState.isScrollInProgress }.collectLatest { isScrolling ->
                if (isScrolling) return@collectLatest
                // A drag's fling, or the move to a tab chosen again, starts a moment after the last move stops
                withFrameNanos { }
                if (isDragged) {
                    isDragged = false
                    if (pagerState.currentPage != currentOpenPage) {
                        currentOnTabChange(LibraryTab.entries[pagerState.currentPage])
                        return@collectLatest
                    }
                }
                launch { pagerState.animateScrollToPage(currentOpenPage) }
            }
        }

        HorizontalPager(pagerState, Modifier.fillMaxSize()) { page ->
            val libraryPage = pages[page]
            // Keeps the scroll position of the view that isn't shown
            val viewStates = rememberSaveableStateHolder()
            val isOpen = page == openPage
            DisposableEffect(Unit) {
                onDispose { if (focusedPage == page) focusedPage = -1 }
            }
            Box(
                Modifier
                    .fillMaxSize()
                    .onFocusChanged { if (it.hasFocus) focusedPage = page else if (focusedPage == page) focusedPage = -1 }
                    .focusRequester(pageFocusRequesters[page])
                    .focusProperties {
                        // A move into a closed page goes to the open page in the same direction
                        onEnter = {
                            if (!isOpen && !pageFocusRequesters[openPage].requestFocus(requestedFocusDirection)) {
                                cancelFocusChange()
                            }
                        }
                        onExit = {
                            when (requestedFocusDirection) {
                                FocusDirection.Left, FocusDirection.Right -> cancelFocusChange()
                                else -> {}
                            }
                        }
                    }
                    .focusGroup(),
            ) {
                // A page out of sight neither asks for the focus nor tells of it
                CompositionLocalProvider(LocalLibraryFocus provides libraryFocus.takeIf { isOpen }) {
                    viewStates.SaveableStateProvider(viewMode) {
                        LibraryView(
                            viewMode = viewMode,
                            roms = libraryPage.roms,
                            isRefreshing = isRefreshing,
                            onRefresh = onRefresh,
                            contentPadding = contentPadding,
                            emptyMessage = stringResource(libraryEmptyReason(libraryPage.tab, libraryPage.hasRomsBeforeFilter, filter, isSearching).message()),
                            onShowAll = onShowAll.takeIf { offersShowAll(filter, libraryPage.hasRomsBeforeFilter, isRefreshing) },
                            resultsKey = resultsKey,
                            onRomClick = onRomClick,
                            onRomConfigClick = onRomConfigClick,
                            retrieveRomIcon = retrieveRomIcon,
                            cachedRomIcon = cachedRomIcon,
                            romMetadata = romMetadata,
                        )
                    }
                }
            }
        }
    }
}

/** One view of the library. */
@Composable
private fun LibraryView(
    viewMode: RomListViewMode,
    roms: List<Rom>?,
    isRefreshing: Boolean,
    onRefresh: () -> Unit,
    contentPadding: PaddingValues,
    emptyMessage: String,
    onShowAll: (() -> Unit)?,
    resultsKey: Any,
    onRomClick: (Rom) -> Unit,
    onRomConfigClick: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
    cachedRomIcon: (Rom) -> RomIcon?,
    romMetadata: StateFlow<RomMetadataSnapshot>,
) {
    val fill = Modifier.fillMaxSize()
    when (viewMode) {
        RomListViewMode.LIST -> RomRows(fill, roms, isRefreshing, onRefresh, contentPadding, emptyMessage, onShowAll, resultsKey, onRomClick, onRomConfigClick, retrieveRomIcon, cachedRomIcon, romMetadata)
        RomListViewMode.GRID, RomListViewMode.MOSAIC -> RomGrid(fill, roms, isRefreshing, onRefresh, contentPadding, emptyMessage, onShowAll, resultsKey, onRomClick, onRomConfigClick, retrieveRomIcon, cachedRomIcon, romMetadata)
    }
}
