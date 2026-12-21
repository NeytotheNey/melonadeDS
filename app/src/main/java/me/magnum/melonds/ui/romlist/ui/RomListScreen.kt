package me.magnum.melonds.ui.romlist.ui

import android.net.Uri
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.PointerEventType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.testTagsAsResourceId
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.LibraryFocusStep
import me.magnum.melonds.ui.common.component.romlist.ShownGames
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.component.romlist.step
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.romlist.LibraryKeyAction
import me.magnum.melonds.ui.romlist.LibraryKeys
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import me.magnum.melonds.ui.romlist.filterLibrary
import me.magnum.melonds.ui.romlist.gamesForFocus
import me.magnum.melonds.ui.romlist.offersShowAll
import me.magnum.melonds.ui.romlist.shown
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

private const val FocusSettleTimeMs = 500L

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
    cachedRomIcon: (Rom) -> RomIcon?,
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
        gamesForFocus(openPage.roms, isRefreshing)?.let { shownGames(it, hasShowAll) }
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
                resultsKey = remember(state.searchQuery, state.filter, sortingMode, sortingOrder) { listOf(state.searchQuery, state.filter, sortingMode, sortingOrder) },
                onRomClick = { rom -> state.openDetails(rom.focusKey) },
                onRomConfigClick = onRomConfigClick,
                retrieveRomIcon = retrieveRomIcon,
                cachedRomIcon = cachedRomIcon,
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

private fun shownGames(roms: List<Rom>, hasShowAll: Boolean): ShownGames {
    return ShownGames(roms.mapTo(HashSet()) { it.focusKey }, roms.firstOrNull()?.focusKey, hasShowAll)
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
            cachedRomIcon = { null },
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
