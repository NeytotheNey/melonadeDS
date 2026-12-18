package me.magnum.melonds.ui.romlist.ui

import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.focusGroup
import androidx.compose.foundation.interaction.DragInteraction
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.PointerEventType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.testTagsAsResourceId
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.LibraryFocusStep
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.ShownGames
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.component.romlist.step
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.romlist.LibraryKeyAction
import me.magnum.melonds.ui.romlist.LibraryKeys
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import me.magnum.melonds.ui.romlist.filterLibrary
import me.magnum.melonds.ui.romlist.firstMosaicItem
import me.magnum.melonds.ui.romlist.gamesForFocus
import me.magnum.melonds.ui.romlist.libraryEmptyReason
import me.magnum.melonds.ui.romlist.libraryOrderLabel
import me.magnum.melonds.ui.romlist.offersShowAll
import me.magnum.melonds.ui.romlist.shown
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

private const val FocusSettleTimeMs = 500L

// Sizes in cells
private const val PAGE_PADDING = 8
private const val SECTION_GAP = 4

/** The game library in the pixel look; it takes its palette from the pixel theme around it and its controller buttons from [keys]. */
@OptIn(ExperimentalComposeUiApi::class)
@Composable
fun RomListScreen(
    roms: List<Rom>?,
    isRefreshing: Boolean,
    hasSearchDirectories: Boolean,
    onSearchQueryChange: (String?) -> Unit,
    sortingMode: SortingMode,
    sortingOrder: SortingOrder,
    onSortChange: (SortingMode) -> Unit,
    viewMode: RomListViewMode,
    onViewModeChange: (RomListViewMode) -> Unit,
    onFirmwareBoot: (ConsoleType) -> Unit,
    onRomSelected: (Rom) -> Unit,
    onRomConfigClick: (Rom) -> Unit,
    onRefresh: () -> Unit,
    onDirectorySelected: (Uri) -> Unit,
    onNavigateToSettings: () -> Unit,
    onNavigateToDsiWareManager: () -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
    romMetadata: StateFlow<RomMetadataSnapshot>,
    hasRetroAchievementsWebApiKey: () -> Boolean,
    onFixMatch: (rom: Rom, isChange: Boolean) -> Unit,
    onRemoveMatch: (Rom) -> Unit,
    keys: LibraryKeys,
    endedGame: String? = null,
    onEndedGameTaken: () -> Unit = { },
) {
    val state = rememberLibraryScreenState()
    val shownView = viewMode.shown()
    val playRom = { rom: Rom ->
        state.focus.requestGame(rom.focusKey)
        onRomSelected(rom)
    }
    LaunchedEffect(Unit) {
        // The view model doesn't keep the query when the app's process ends, but this screen does
        if (state.searchQuery.isNotEmpty()) {
            onSearchQueryChange(state.searchQuery)
        }
    }
    LibraryKeysEffect(keys, state.focus::onKeyPress) { action -> state.onKeyAction(action, hasSearchDirectories) }
    // Stops with the activity, so this costs nothing during a game
    val metadataSnapshot by romMetadata.collectAsStateWithLifecycle()
    val pages = remember(roms, state.filter, if (state.filter == RomLibraryFilter.HAS_ACHIEVEMENTS) metadataSnapshot else null) {
        LibraryTab.entries.map { tab ->
            val tabRoms = roms?.filter { tab.includes(it.system) }
            LibraryPage(
                tab = tab,
                hasRomsBeforeFilter = !tabRoms.isNullOrEmpty(),
                roms = tabRoms?.let {
                    filterLibrary(
                        items = it,
                        filter = state.filter,
                        isPlayed = { rom -> rom.lastPlayed != null },
                        hasAchievements = { rom -> metadataSnapshot.metadataFor(rom).hasAchievements },
                    )
                },
            )
        }
    }

    val openPage = pages[state.tab.ordinal]
    val hasShowAll = offersShowAll(state.filter, openPage.hasRomsBeforeFilter, isRefreshing)
    val shownGames = remember(openPage, shownView, hasShowAll, isRefreshing) {
        gamesForFocus(openPage.roms, isRefreshing)?.let { shownGames(it, shownView, hasShowAll) }
    }
    LibraryFocusEffects(state, shownView, shownGames)
    LaunchedEffect(endedGame) {
        endedGame?.let {
            state.focus.requestGame(it)
            onEndedGameTaken()
        }
    }

    Box(
        Modifier
            .fillMaxSize()
            .background(PixelTheme.palette.background)
            .onTouchDown(state.focus::dropRequest)
            .semantics { testTagsAsResourceId = true },
    ) {
        LibraryFrame(
            state = state,
            status = if (hasSearchDirectories) libraryStatus(sortingMode, sortingOrder, state.filter, openPage.roms?.size) else null,
            viewMode = shownView,
            onViewModeChange = onViewModeChange,
            onSearchQueryChange = onSearchQueryChange,
        ) { modifier, insets ->
            if (!hasSearchDirectories) {
                NoSearchDirectoriesContent(modifier.windowInsetsPadding(insets), onDirectorySelected)
                return@LibraryFrame
            }
            LibraryContent(
                modifier = modifier,
                viewMode = shownView,
                pages = pages,
                openTab = state.tab,
                onTabChange = state::chooseTab,
                isRefreshing = isRefreshing,
                onRefresh = onRefresh,
                contentPadding = libraryContentPadding(insets.asPaddingValues()),
                filter = state.filter,
                isSearching = state.searchQuery.isNotBlank(),
                onShowAll = { state.chooseFilter(RomLibraryFilter.ALL) },
                resultsKey = listOf(state.searchQuery, state.filter, sortingMode, sortingOrder),
                sortingMode = sortingMode,
                sortingOrder = sortingOrder,
                onRomClick = { rom -> state.openDetails(rom.focusKey) },
                onRomPlay = playRom,
                onRomConfigClick = onRomConfigClick,
                retrieveRomIcon = retrieveRomIcon,
                romMetadata = romMetadata,
            )
        }

        when (state.panel) {
            LibraryPanel.SORT_FILTER -> SortFilterPanel(
                sortingMode = sortingMode,
                sortingOrder = sortingOrder,
                onSortChange = {
                    onSortChange(it)
                    state.showNewResults()
                },
                filter = state.filter,
                onFilterChange = state::chooseFilter,
                onClose = state::closePanel,
            )
            LibraryPanel.MORE -> MorePanel(onNavigateToSettings, onNavigateToDsiWareManager, onRefresh, onFirmwareBoot, state::closePanel)
            null -> {}
        }

        val detailsRom = state.detailsGame?.let { game -> roms?.firstOrNull { it.focusKey == game } }
        if (detailsRom != null) {
            LibraryDetails(
                rom = detailsRom,
                metadataSnapshot = metadataSnapshot,
                hasRetroAchievementsWebApiKey = hasRetroAchievementsWebApiKey,
                onClose = state::closeDetails,
                onPlay = {
                    state.closeDetails()
                    playRom(detailsRom)
                },
                onSettings = {
                    state.closeDetails()
                    onRomConfigClick(detailsRom)
                },
                onFixMatch = onFixMatch,
                onRemoveMatch = onRemoveMatch,
                retrieveRomIcon = retrieveRomIcon,
            )
        } else if (roms != null && state.detailsGame != null) {
            // The ROM is gone since
            LaunchedEffect(Unit) {
                state.closeDetails()
            }
        }
    }
}

/** The games of one [tab], null while they load; [hasRomsBeforeFilter] says whether the filter had any to choose from. */
private class LibraryPage(val tab: LibraryTab, val hasRomsBeforeFilter: Boolean, val roms: List<Rom>?)

@Composable
private fun LibraryKeysEffect(keys: LibraryKeys, onPress: () -> Unit, onAction: (LibraryKeyAction) -> Unit) {
    SideEffect {
        keys.onPress = onPress
        keys.onAction = onAction
    }
    DisposableEffect(keys) {
        onDispose {
            keys.onPress = null
            keys.onAction = null
        }
    }
}

/** Tells of every new touch without taking it from what it's on. */
private fun Modifier.onTouchDown(onDown: () -> Unit): Modifier = pointerInput(onDown) {
    awaitPointerEventScope {
        while (true) {
            if (awaitPointerEvent(PointerEventPass.Initial).type == PointerEventType.Press) onDown()
        }
    }
}

private fun shownGames(roms: List<Rom>, viewMode: RomListViewMode, hasShowAll: Boolean): ShownGames {
    val first = if (viewMode == RomListViewMode.MOSAIC) firstMosaicItem(roms) { it.lastPlayed?.time } else roms.firstOrNull()
    return ShownGames(roms.mapTo(HashSet()) { it.focusKey }, first?.focusKey, hasShowAll)
}

/** Carries out the focus's one request, and asks for the same game when the library resumes or shows a new view or order. */
@Composable
private fun LibraryFocusEffects(state: LibraryScreenState, viewMode: RomListViewMode, games: ShownGames?) {
    val focus = state.focus
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    LifecycleEventEffect(Lifecycle.Event.ON_RESUME) {
        focus.onResume()
    }
    // Read before the new tiles replace the old, since Compose then moves the focus elsewhere
    val gameBefore = remember(viewMode, games) { focus.lastGame }
    LaunchedEffect(viewMode, games) {
        if (state.usesKeys && !state.isCovered) {
            focus.keepOn(gameBefore)
        }
    }

    val request = focus.request ?: return
    val step = request.step(games, state.usesKeys, state.isCovered)
    LaunchedEffect(request, games, step) {
        focus.carryOut(request, step)
    }
    if (step !is LibraryFocusStep.Waiting) {
        val currentStep by rememberUpdatedState(step)
        LaunchedEffect(request) {
            // A search or sort can bring its games later, so the request stays for a moment
            delay(FocusSettleTimeMs)
            if (lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) {
                focus.settle(request, currentStep)
            }
        }
    }
}

/** The number of games, which is null while they load, the filter if there is one, and the order; the number first, as a narrow header cuts the end. */
@Composable
private fun libraryStatus(sortingMode: SortingMode, sortingOrder: SortingOrder, filter: RomLibraryFilter, gameCount: Int?): String {
    return listOfNotNull(
        gameCount?.let { pluralStringResource(R.plurals.rom_library_game_count, it, it) },
        if (filter != RomLibraryFilter.ALL) stringResource(filter.label()) else null,
        stringResource(libraryOrderLabel(sortingMode, sortingOrder).label()),
    ).joinToString(" · ")
}

/** The header or search field, the tabs and the hints around [content], which gets the window insets left for it; null [status] means there is no library yet. */
@Composable
private fun LibraryFrame(
    state: LibraryScreenState,
    status: String?,
    viewMode: RomListViewMode,
    onViewModeChange: (RomListViewMode) -> Unit,
    onSearchQueryChange: (String?) -> Unit,
    content: @Composable (Modifier, WindowInsets) -> Unit,
) {
    val closeSearch = {
        state.closeSearch()
        onSearchQueryChange(null)
    }
    BackHandler(state.isSearchActive, closeSearch)

    CompositionLocalProvider(LocalLibraryFocus provides state.focus) {
        Column(
            Modifier
                .fillMaxSize()
                .then(if (state.isCovered) Modifier.clearAndSetSemantics { } else Modifier)
                .focusProperties { onEnter = { if (state.isCovered) cancelFocusChange() } }
                .focusGroup(),
        ) {
            Column(
                Modifier
                    .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Top))
                    .padding(horizontal = cellsDp(PAGE_PADDING), vertical = cellsDp(SECTION_GAP)),
                verticalArrangement = Arrangement.spacedBy(cellsDp(SECTION_GAP)),
            ) {
                FocusRow {
                    if (state.isSearchActive) {
                        LibrarySearchBar(
                            query = state.searchQuery,
                            onQueryChange = { query ->
                                state.changeQuery(query)
                                onSearchQueryChange(query)
                            },
                            fieldFocusRequester = state.focus.searchFocusRequester,
                            onGoToResults = state::goToResults,
                            onClose = closeSearch,
                        )
                    } else {
                        LibraryHeader(
                            status = status,
                            viewMode = viewMode,
                            onViewModeChange = onViewModeChange,
                            onSearchClick = state::openSearch,
                            onSortFilterClick = { state.openPanel(LibraryPanel.SORT_FILTER) },
                            onMoreClick = { state.openPanel(LibraryPanel.MORE) },
                        )
                    }
                }
                if (status != null) {
                    // From the last tabs, the close tile is nearer than the search field
                    FocusRow(upFocusRequester = state.focus.searchFocusRequester.takeIf { state.isSearchActive }) { LibraryTabs(state.tab, state::chooseTab) }
                }
            }
            // With the hints below it, the content ends above the navigation bar
            val contentSides = if (state.usesKeys) WindowInsetsSides.Horizontal else WindowInsetsSides.Horizontal + WindowInsetsSides.Bottom
            content(Modifier.weight(1f).fillMaxWidth(), WindowInsets.safeDrawing.only(contentSides))
            if (state.usesKeys) {
                LibraryHints(
                    hasGames = status != null,
                    modifier = Modifier
                        .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Bottom))
                        .padding(horizontal = cellsDp(PAGE_PADDING), vertical = cellsDp(SECTION_GAP)),
                )
            }
        }
    }
}

// D-pad goes by bounds, so left and right at a row's ends would otherwise find something above or below it
@Composable
private fun FocusRow(upFocusRequester: FocusRequester? = null, content: @Composable () -> Unit) {
    Box(
        Modifier
            .focusProperties {
                onExit = {
                    when (requestedFocusDirection) {
                        FocusDirection.Left, FocusDirection.Right -> cancelFocusChange()
                        FocusDirection.Up -> upFocusRequester?.requestFocus()
                        else -> {}
                    }
                }
            }
            .focusGroup(),
    ) {
        content()
    }
}

/**
 * The tabs' [pages] side by side in a pager, each in the view [viewMode]; a swipe to another page opens its tab as a tap on it would.
 * Up from the first row goes to the open tab, and left and right stop at the edges of the open page.
 */
@Composable
private fun LibraryContent(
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
    sortingMode: SortingMode,
    sortingOrder: SortingOrder,
    onRomClick: (Rom) -> Unit,
    onRomPlay: (Rom) -> Unit,
    onRomConfigClick: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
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
                            sortingMode = sortingMode,
                            sortingOrder = sortingOrder,
                            onRomClick = onRomClick,
                            onRomPlay = onRomPlay,
                            onRomConfigClick = onRomConfigClick,
                            retrieveRomIcon = retrieveRomIcon,
                            romMetadata = romMetadata,
                        )
                    }
                }
            }
        }
    }
}

/** One view of the library; the mosaic is hidden for now, but still has its place here. */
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
    sortingMode: SortingMode,
    sortingOrder: SortingOrder,
    onRomClick: (Rom) -> Unit,
    onRomPlay: (Rom) -> Unit,
    onRomConfigClick: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
    romMetadata: StateFlow<RomMetadataSnapshot>,
) {
    val fill = Modifier.fillMaxSize()
    when (viewMode) {
        RomListViewMode.LIST -> RomRows(fill, roms, isRefreshing, onRefresh, contentPadding, emptyMessage, onShowAll, resultsKey, onRomClick, onRomConfigClick, retrieveRomIcon, romMetadata)
        RomListViewMode.GRID -> RomGrid(fill, roms, isRefreshing, onRefresh, contentPadding, emptyMessage, onShowAll, resultsKey, onRomClick, onRomConfigClick, retrieveRomIcon, romMetadata)
        RomListViewMode.MOSAIC -> RomMosaic(
            modifier = fill,
            roms = roms,
            isRefreshing = isRefreshing,
            onRefresh = onRefresh,
            contentPadding = contentPadding,
            emptyMessage = emptyMessage,
            onShowAll = onShowAll,
            resultsKey = resultsKey,
            sortingMode = sortingMode,
            sortingOrder = sortingOrder,
            onRomClick = onRomClick,
            onRomPlay = onRomPlay,
            onRomConfigClick = onRomConfigClick,
            retrieveRomIcon = retrieveRomIcon,
            romMetadata = romMetadata,
        )
    }
}

@Composable
private fun LibraryDetails(
    rom: Rom,
    metadataSnapshot: RomMetadataSnapshot,
    hasRetroAchievementsWebApiKey: () -> Boolean,
    onClose: () -> Unit,
    onPlay: () -> Unit,
    onSettings: () -> Unit,
    onFixMatch: (rom: Rom, isChange: Boolean) -> Unit,
    onRemoveMatch: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
) {
    val metadata = metadataSnapshot.metadataFor(rom)
    val isChange = metadata.hasRetroAchievementsData || metadata.isManualMatch
    GameDetails(
        rom = rom,
        metadata = metadata,
        isHashUnmatched = metadataSnapshot.isUnmatched(rom),
        hasWebApiKey = remember(rom.uri) { hasRetroAchievementsWebApiKey() },
        onClose = onClose,
        onPlay = onPlay,
        onSettings = onSettings,
        // A ROM with no hash has nothing to store a match under
        matchActions = if (rom.retroAchievementsHash.isBlank()) null else RomMatchActions(
            isChange = isChange,
            onFixOrChange = { onFixMatch(rom, isChange) },
            onRemove = if (metadata.isManualMatch) ({ onRemoveMatch(rom) }) else null,
        ),
        retrieveRomIcon = retrieveRomIcon,
    )
}

@Composable
private fun PreviewScreen(viewMode: RomListViewMode) {
    PixelTheme {
        RomListScreen(
            roms = PreviewRomLibrary.roms,
            isRefreshing = false,
            hasSearchDirectories = true,
            onSearchQueryChange = { },
            sortingMode = SortingMode.RECENTLY_PLAYED,
            sortingOrder = SortingOrder.DESCENDING,
            onSortChange = { },
            viewMode = viewMode,
            onViewModeChange = { },
            onFirmwareBoot = { },
            onRomSelected = { },
            onRomConfigClick = { },
            onRefresh = { },
            onDirectorySelected = { },
            onNavigateToSettings = { },
            onNavigateToDsiWareManager = { },
            retrieveRomIcon = { PreviewRomLibrary.icon },
            romMetadata = PreviewRomLibrary.metadataSnapshot,
            hasRetroAchievementsWebApiKey = { true },
            onFixMatch = { _, _ -> },
            onRemoveMatch = { },
            keys = remember { LibraryKeys() },
        )
    }
}

@MelonPreviewSet
@Composable
private fun PreviewRomListScreenList() {
    PreviewScreen(RomListViewMode.LIST)
}

@MelonPreviewSet
@Composable
private fun PreviewRomListScreenGrid() {
    PreviewScreen(RomListViewMode.GRID)
}
