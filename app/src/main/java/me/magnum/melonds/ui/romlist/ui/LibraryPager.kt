package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.focusGroup
import androidx.compose.foundation.gestures.Orientation
import androidx.compose.foundation.interaction.DragInteraction
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.plus
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.PagerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import me.magnum.melonds.ui.romlist.libraryEmptyReason
import me.magnum.melonds.ui.romlist.offersShowAll

/** The games of one [tab], null while they load; [hasRomsBeforeFilter] says whether the filter had any to choose from. */
internal class LibraryPage(val tab: LibraryTab, val hasRomsBeforeFilter: Boolean, val roms: List<Rom>?) {
    private val places by lazy { roms.orEmpty().withIndex().associate { (index, rom) -> rom.focusKey to index } }

    /** The place of the game with [key], or -1. */
    fun indexOf(key: String): Int = places[key] ?: -1
}

/** What the library's views show and do, the same for each tab. */
internal class LibraryViewState(
    val metadata: RomMetadataSnapshot,
    val art: GameArtSource,
    val actions: GameActions,
    val isRefreshing: Boolean,
    val onRefresh: () -> Unit,
    val filter: RomLibraryFilter,
    val isSearching: Boolean,
    val onShowAll: () -> Unit,
    val resultsKey: Any,
    /** Takes the game at the end edge of the large picture, null while there is none. */
    val onGameAtEnd: (ShownGame?) -> Unit,
)

/** The open tab's games as pictures, or the tabs' lists or grids side by side, with their [letters] if there are any; from the controls, keys come in at the game that is shown large, and stop at the edges. */
@Composable
internal fun LibraryContent(state: LibraryScreenState, viewMode: RomListViewMode, pages: List<LibraryPage>, view: LibraryViewState, letters: LibraryLetters?, isDirectionHeld: () -> Boolean, room: ContentRoom, modifier: Modifier) {
    val libraryFocus = LocalLibraryFocus.current
    val openPage = pages[state.tab.ordinal]
    val edges = Modifier
        .focusProperties {
            onEnter = {
                val shown = openPage.roms?.getOrNull(state.shownIndex(openPage))
                // A request by the game's own tile is let in
                if (requestedFocusDirection != FocusDirection.Enter && shown != null && libraryFocus != null) {
                    cancelFocusChange()
                    libraryFocus.requestGame(shown.focusKey)
                }
            }
            onExit = {
                when (requestedFocusDirection) {
                    FocusDirection.Left, FocusDirection.Right -> cancelFocusChange()
                    FocusDirection.Up -> libraryFocus?.focusOpenTab()
                    else -> {}
                }
            }
        }
        .focusGroup()
    val popup = remember { LetterPopup() }
    // With keys in use, a scroll only follows the selected game, whose letter shows then
    val onFastScroll = { page: LibraryPage, scroller: GameScroller -> if (!state.usesKeys && !state.isCovered && page.tab == state.tab) popup.show(scroller) }
    Box(modifier) {
        // Keeps the places of the view that isn't shown
        val viewStates = rememberSaveableStateHolder()
        viewStates.SaveableStateProvider(viewMode) {
            when (viewMode) {
                RomListViewMode.LIST -> Box(edges) {
                    LibraryLists(state, pages, view, room) { page, shownKey ->
                        RomRows(page, shownKey, view.metadata, view.art, view.actions, room.padding, view.resultsKey, onFastScroll = { onFastScroll(page, it) })
                    }
                }
                RomListViewMode.TILES -> Box(edges) {
                    val gridRoom = ContentRoom(room.sizes, room.padding + PaddingValues(vertical = GRID_EDGE))
                    LibraryLists(state, pages, view, gridRoom) { page, shownKey ->
                        GameGrid(page, shownKey, view.metadata, view.art, view.actions, room.sizes, gridRoom.padding, view.resultsKey, onFastScroll = { onFastScroll(page, it) })
                    }
                }
                // D-pad goes by the bounds of the group, which must not reach under the controls as the picture does
                RomListViewMode.GRID, RomListViewMode.MOSAIC -> LibraryPictures(state, openPage, view, room, onFastScroll = { onFastScroll(openPage, it) }, edges)
            }
        }
        if (letters != null) {
            LettersBeside(letters, viewMode, room)
            if (letters.all.size > 1) {
                Box(Modifier.matchParentSize().padding(popupArea(viewMode, room)), contentAlignment = Alignment.Center) {
                    // Another tab or view, or a panel, takes the popup away at once
                    key(state.tab, viewMode, state.isCovered) {
                        LetterPopupBox(popup, letters, selectedGame = { state.focus.selectedGame }, isDirectionHeld)
                    }
                }
            }
        }
    }
}

/** What is around the games, or around the cover of a picture. */
@Composable
private fun popupArea(viewMode: RomListViewMode, room: ContentRoom): PaddingValues {
    if (viewMode != RomListViewMode.GRID) return room.padding
    val end = room.padding.calculateEndPadding(LocalLayoutDirection.current) + room.sizes.margin
    return PaddingValues(start = room.coverStart, top = room.padding.calculateTopPadding(), end = end, bottom = room.sizes.strip + gapUnderCover(room.sizes))
}

/** The [letters] in the end margin of a list or a grid, or between a picture's cover and the strip. */
@Composable
private fun BoxScope.LettersBeside(letters: LibraryLetters, viewMode: RomListViewMode, room: ContentRoom) {
    val sizes = room.sizes
    val end = room.padding.calculateEndPadding(LocalLayoutDirection.current)
    if (viewMode == RomListViewMode.GRID) {
        val place = Modifier.align(Alignment.BottomStart).padding(start = room.coverStart, end = end + sizes.margin, bottom = sizes.strip)
        LetterRail(letters, Orientation.Horizontal, isOverPicture = true, place.fillMaxWidth().height(gapUnderCover(sizes)))
    } else {
        // A narrow margin has just enough room beside the brackets
        val start = if (viewMode == RomListViewMode.TILES && !sizes.isWide) BRACKET_REACH else 0.dp
        val place = Modifier.align(Alignment.TopEnd).padding(top = room.padding.calculateTopPadding(), end = end - sizes.margin, bottom = room.padding.calculateBottomPadding())
        LetterRail(letters, Orientation.Vertical, isOverPicture = false, place.width(sizes.margin - start).fillMaxHeight())
    }
}

/** The key of the game that [page] shows large, read without a recomposition of what holds the games. */
@Composable
private fun rememberShownKey(state: LibraryScreenState, page: LibraryPage): () -> String? {
    val shownKey = remember(state, page) { derivedStateOf { page.roms?.getOrNull(state.shownIndex(page))?.focusKey } }
    return remember(shownKey) { { shownKey.value } }
}

/** The shown game's picture over the strip, or over a message; [modifier] is for the part that takes the focus. */
@Composable
private fun LibraryPictures(state: LibraryScreenState, page: LibraryPage, view: LibraryViewState, room: ContentRoom, onFastScroll: (GameScroller) -> Unit, modifier: Modifier) {
    val libraryFocus = LocalLibraryFocus.current
    val hadFocus = remember(page.tab) { libraryFocus?.focusedGame != null }
    // Chips that go no longer tell of the focus they had
    DisposableEffect(page.tab) {
        libraryFocus?.focusedGame?.let { libraryFocus.onGameFocusChanged(it, hasFocus = false) }
        onDispose { }
    }
    // The focus waits on the open tab until a chip of that one takes it
    LaunchedEffect(page.tab) {
        if (hadFocus) libraryFocus?.restOnOpenTab()
    }
    // Keeps each tab's place in the strip
    val tabStates = rememberSaveableStateHolder()
    // The provider alone would keep the old chips until the next layout, and one of them would take the focus just before it goes
    key(page.tab) {
        tabStates.SaveableStateProvider(page.tab) {
            LibraryPageContainer(page, view, room, modifier) { roms ->
                val shownKey = rememberShownKey(state, page)
                Column(Modifier.fillMaxSize()) {
                    ShownPicture(roms, page, shownKey, view, room, isCovered = { state.isCovered }, Modifier.weight(1f).fillMaxWidth())
                    GameStrip(page, shownKey, view.metadata, view.art, view.actions, room.sizes, view.resultsKey, onFastScroll, modifier, startInset = room.barStart)
                }
            }
        }
    }
}

@Composable
private fun ShownPicture(roms: List<Rom>, page: LibraryPage, shownKey: () -> String?, view: LibraryViewState, room: ContentRoom, isCovered: () -> Boolean, modifier: Modifier) {
    val libraryFocus = LocalLibraryFocus.current
    val index = shownKey()?.let(page::indexOf) ?: -1
    val rom = roms.getOrNull(index) ?: return Box(modifier)
    val metadata = view.metadata.metadataFor(rom)
    val title = metadata.displayTitle(rom)
    val cover = metadata.cover
    LibraryArt(
        game = remember(rom, title, cover) { ShownGame(rom, title, cover) },
        room = room,
        art = view.art,
        isCovered = isCovered,
        onGameAtEnd = view.onGameAtEnd,
        onStep = { step -> roms.getOrNull(index + step)?.let { libraryFocus?.pick(it.focusKey) } },
        onPlay = { view.actions.onTap(rom) },
        onSettings = { view.actions.onSettings(rom) },
        modifier = modifier,
    )
}

/** The tabs in a pager, with the [games] of each as a list or a grid; a swipe opens its tab as a tap would. */
@Composable
private fun LibraryLists(state: LibraryScreenState, pages: List<LibraryPage>, view: LibraryViewState, room: ContentRoom, games: @Composable (page: LibraryPage, shownKey: () -> String?) -> Unit) {
    val libraryFocus = LocalLibraryFocus.current
    val openTab = state.tab
    val openPage = openTab.ordinal
    // Not saved, as the open tab is, and the pager starts there
    val pagerState = remember { PagerState(currentPage = openPage) { LibraryTab.entries.size } }
    val pageFocusRequesters = remember { List(pages.size) { FocusRequester() } }
    // The page that holds the focus, or -1
    var focusedPage by remember { mutableIntStateOf(-1) }
    // The closed page's tiles may keep the focus while the pager moves away, and no longer tell of it, so the open page's tile can take it
    DisposableEffect(openTab) {
        libraryFocus?.focusedGame?.let { libraryFocus.onGameFocusChanged(it, hasFocus = false) }
        onDispose { }
    }
    val slides = rememberTerminalMotion().wipes
    // A new open page: the focus leaves the closed page for the open tab until the open page's tile takes it, and the pager moves to the open page, also from part way
    LaunchedEffect(openTab) {
        if (focusedPage != -1 && focusedPage != openPage) {
            libraryFocus?.restOnOpenTab()
        }
        pagerState.moveTo(openPage, slides)
    }
    SwipedTabEffect(pagerState, openPage, slides) { state.chooseTab(LibraryTab.entries[it]) }

    HorizontalPager(pagerState, Modifier.fillMaxSize()) { page ->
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
                val libraryPage = pages[page]
                LibraryPageContainer(libraryPage, view, room) {
                    games(libraryPage, rememberShownKey(state, libraryPage))
                }
            }
        }
    }
}

private suspend fun PagerState.moveTo(page: Int, slides: Boolean) {
    if (slides) animateScrollToPage(page) else scrollToPage(page)
}

/** When the pager stops, a drag since it last stopped opens the tab it stopped on through [onSwiped]; anything else leaves the pager on the open tab. */
@Composable
private fun SwipedTabEffect(pagerState: PagerState, openPage: Int, slides: Boolean, onSwiped: (Int) -> Unit) {
    val currentOpenPage by rememberUpdatedState(openPage)
    val currentOnSwiped by rememberUpdatedState(onSwiped)
    val currentSlides by rememberUpdatedState(slides)
    LaunchedEffect(pagerState) {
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
                    currentOnSwiped(pagerState.currentPage)
                    return@collectLatest
                }
            }
            launch { pagerState.moveTo(currentOpenPage, currentSlides) }
        }
    }
}

@Composable
private fun LibraryPageContainer(page: LibraryPage, view: LibraryViewState, room: ContentRoom, modifier: Modifier = Modifier, content: @Composable (List<Rom>) -> Unit) {
    RomLibraryContainer(
        modifier = Modifier.fillMaxSize(),
        roms = page.roms,
        isRefreshing = view.isRefreshing,
        onRefresh = view.onRefresh,
        contentPadding = room.padding,
        messageModifier = modifier,
        emptyMessage = stringResource(libraryEmptyReason(page.tab, page.hasRomsBeforeFilter, view.filter, view.isSearching).message()),
        onShowAll = view.onShowAll.takeIf { offersShowAll(view.filter, page.hasRomsBeforeFilter, view.isRefreshing) },
        content = content,
    )
}
