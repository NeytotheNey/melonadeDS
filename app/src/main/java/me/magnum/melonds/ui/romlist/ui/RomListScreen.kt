package me.magnum.melonds.ui.romlist.ui

import android.content.res.Configuration.UI_MODE_NIGHT_YES
import android.net.Uri
import android.os.SystemClock
import android.view.ViewTreeObserver
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.State
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.PointerEventType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.testTagsAsResourceId
import androidx.compose.ui.tooling.preview.Preview
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.LibraryFocusStep
import me.magnum.melonds.ui.common.component.romlist.ShownGames
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.component.romlist.rememberLastBackdrop
import me.magnum.melonds.ui.common.component.romlist.rememberTint
import me.magnum.melonds.ui.common.component.romlist.step
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.romlist.LibraryKeyAction
import me.magnum.melonds.ui.romlist.LibraryKeys
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import me.magnum.melonds.ui.romlist.SavedSlots
import me.magnum.melonds.ui.romlist.ShownGameConfirm
import me.magnum.melonds.ui.romlist.TouchEnd
import me.magnum.melonds.ui.romlist.filterLibrary
import me.magnum.melonds.ui.romlist.gamesForFocus
import me.magnum.melonds.ui.romlist.offersShowAll
import me.magnum.melonds.ui.romlist.shown
import me.magnum.melonds.ui.romlist.titleLetter
import me.magnum.melonds.ui.romlist.titleLetters
import me.magnum.melonds.ui.romlist.ui.preview.LibraryPreviewTheme
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

private const val FocusSettleTimeMs = 500L
// A second tap on the way into a game must not start it twice
private const val StartPauseMs = 1000L

/** The game library in the Terminal look, with what is open in [state]; it takes its colors from the theme around it and its controller buttons from [keys]. */
@OptIn(ExperimentalComposeUiApi::class)
@Composable
internal fun RomListScreen(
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
    art: GameArtSource,
    loadSavedSlots: suspend (Rom) -> SavedSlots?,
    romMetadata: StateFlow<RomMetadataSnapshot>,
    downloadsCovers: Boolean,
    hasRetroAchievementsWebApiKey: () -> Boolean,
    onFixMatch: (rom: Rom, isChange: Boolean) -> Unit,
    onRemoveMatch: (Rom) -> Unit,
    keys: LibraryKeys,
    onLowWindowChange: (Boolean) -> Unit = { },
    endedGame: String? = null,
    onEndedGameTaken: () -> Unit = { },
    state: LibraryScreenState = rememberLibraryScreenState(),
) {
    val shownView = viewMode.shown()
    val playRom = rememberGameStart { rom ->
        state.goToPlayedGame(rom.focusKey)
        onRomSelected(rom)
    }
    LaunchedEffect(Unit) {
        // The view model doesn't keep the query when the app's process ends, but this screen does
        if (state.searchQuery.isNotEmpty()) {
            onSearchQueryChange(state.searchQuery)
        }
    }
    // Stops with the activity, so this costs nothing during a game
    val metadataSnapshot by romMetadata.collectAsStateWithLifecycle()
    val pages = rememberPages(roms, state.filter, metadataSnapshot)
    val openPage = pages[state.tab.ordinal]
    // Read only by what shows it, so that a new selection leaves the rest of the screen alone
    val shownRom = remember(state, openPage) { derivedStateOf { openPage.roms?.getOrNull(state.shownIndex(openPage)) } }
    val hasShownGame by remember(shownRom) { derivedStateOf { shownRom.value != null } }
    LaunchedEffect(state, openPage) {
        // Not a game that is shown only for want of another, as new results still come with another first game
        snapshotFlow { shownRom.value?.focusKey?.takeIf { it == state.focus.selectedGame } }.collect { selected ->
            selected?.let { state.rememberSelected(openPage.tab, it) }
        }
    }
    LibraryKeysEffect(
        keys = keys,
        onPress = { isDirection -> state.onKeyPress(isDirection, shownRom.value?.focusKey) },
        onAction = { action -> state.onKeyAction(action, hasSearchDirectories, shownRom.value?.focusKey) },
    )
    ShownGameConfirmEffect(
        keys = keys,
        isActive = { hasSearchDirectories && state.playsWithoutFocus && shownRom.value != null },
        hasFocusedGame = { state.focus.focusedGame != null },
        onPress = { isHeld -> shownRom.value?.let(if (isHeld) onRomConfigClick else playRom) },
    )
    TouchEndEffect(keys) { state.onTouchModeEnd(shownRom.value?.focusKey.takeIf { hasSearchDirectories }) }

    val hasShowAll = offersShowAll(state.filter, openPage.hasRomsBeforeFilter, isRefreshing)
    val shownGames = remember(openPage, shownView, hasShowAll, isRefreshing) {
        gamesForFocus(openPage.roms, isRefreshing)?.let { shownGames(it, hasShowAll, state.rememberedGame(openPage.tab)) }
    }
    LibraryFocusEffects(state, shownView, shownGames, hasSearchDirectories)
    LaunchedEffect(endedGame) {
        endedGame?.let {
            state.goToPlayedGame(it)
            onEndedGameTaken()
        }
    }

    val actions = rememberGameActions(state, pages, playRom, onRomConfigClick)
    val resultsKey = remember(state.searchQuery, state.filter, sortingMode, sortingOrder) { listOf(state.searchQuery, state.filter, sortingMode, sortingOrder) }
    // The one that the details' backdrop goes on from
    var gameAtEnd by remember { mutableStateOf<ShownGame?>(null) }
    val isSearching = state.searchQuery.isNotBlank()
    val view = remember(metadataSnapshot, art, actions, isRefreshing, onRefresh, state.filter, isSearching, resultsKey) {
        LibraryViewState(metadataSnapshot, art, actions, isRefreshing, onRefresh, state.filter, isSearching, onShowAll = { state.chooseFilter(RomLibraryFilter.ALL) }, resultsKey = resultsKey, onGameAtEnd = { gameAtEnd = it })
    }
    val status = LibraryStatus(
        order = if (hasSearchDirectories) libraryStatus(sortingMode, sortingOrder, state.filter) else null,
        position = {
            shownRom.value?.let { stringResource(R.string.terminal_library_position, openPage.indexOf(it.focusKey) + 1, openPage.roms?.size ?: 0) }
        },
        title = { shownRom.value?.let { metadataSnapshot.metadataFor(it).displayTitle(it) } },
    )
    val letters = if (sortingMode == SortingMode.ALPHABETICALLY) rememberLetters(openPage, metadataSnapshot, sortingOrder, shownRom) else null
    val controls = LibraryControls(
        tabCounts = remember(pages) { pages.mapNotNull { page -> page.roms?.let { page.tab to it.size } }.toMap() },
        viewMode = shownView,
        isFiltered = state.filter != RomLibraryFilter.ALL,
        onViewModeChange = onViewModeChange,
        onSearchQueryChange = onSearchQueryChange,
        moreMenu = { MoreMenu(state, keys, onNavigateToSettings, onNavigateToDsiWareManager, onRefresh, onFirmwareBoot) },
    )

    Box(
        Modifier
            .fillMaxSize()
            .background(TerminalTheme.colors.ground)
            .onTouchDown(state.focus::dropRequest)
            .semantics { testTagsAsResourceId = true },
    ) {
        val openDetails = { shownRom.value?.let { state.openDetails(it.focusKey) } ?: Unit }
        val playShown = { shownRom.value?.let(playRom) ?: Unit }
        val openShownSettings = { shownRom.value?.let(actions.onSettings) ?: Unit }
        LibraryFrame(
            state = state,
            hasLibrary = hasSearchDirectories,
            hasShownGame = hasShownGame,
            controls = controls,
            status = status,
            onLowWindowChange = onLowWindowChange,
            backdrop = {
                val pictured = gameAtEnd
                rememberLastBackdrop(if (pictured != null) pictured.cover else shownRom.value?.let { metadataSnapshot.metadataFor(it).cover })
            },
            details = { sizes, bottomInset, modifier ->
                val shownInfo = shownRom.value?.let { rememberShownInfo(it, metadataSnapshot, art, loadSavedSlots) }
                val isArt = shownView == RomListViewMode.GRID
                if (sizes.isWide) {
                    GameSide(shownInfo, sizes, isArt, bottomInset, openDetails, playShown, openShownSettings, modifier)
                } else if (shownInfo != null) {
                    GameFoot(shownInfo, status, sizes, isArt, bottomInset, openDetails, playShown, openShownSettings, modifier)
                }
            },
        ) { modifier, room ->
            if (hasSearchDirectories) {
                LibraryContent(state, shownView, pages, view, letters, keys::isDirectionHeld, room, modifier)
            } else {
                NoSearchDirectoriesContent(modifier.padding(room.padding), onDirectorySelected)
            }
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
            // In the header, at its button
            LibraryPanel.MORE, null -> {}
        }

        val detailsRom = state.detailsGame?.let { game -> roms?.firstOrNull { it.focusKey == game } }
        if (detailsRom != null) {
            LibraryDetails(
                rom = detailsRom,
                metadataSnapshot = metadataSnapshot,
                downloadsCovers = downloadsCovers,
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
                art = art,
            )
        } else if (roms != null && state.detailsGame != null) {
            // The ROM is gone since
            LaunchedEffect(Unit) {
                state.closeDetails()
            }
        }
    }
}

/** Each tab's games that the filter leaves. */
@Composable
private fun rememberPages(roms: List<Rom>?, filter: RomLibraryFilter, metadata: RomMetadataSnapshot): List<LibraryPage> {
    return remember(roms, filter, if (filter == RomLibraryFilter.HAS_ACHIEVEMENTS) metadata else null) {
        LibraryTab.entries.map { tab ->
            val tabRoms = roms?.filter { tab.includes(it.system) }
            LibraryPage(
                tab = tab,
                hasRomsBeforeFilter = !tabRoms.isNullOrEmpty(),
                roms = tabRoms?.let {
                    filterLibrary(
                        items = it,
                        filter = filter,
                        isPlayed = { rom -> rom.lastPlayed != null },
                        hasAchievements = { rom -> metadata.metadataFor(rom).hasAchievements },
                    )
                },
            )
        }
    }
}

/** The letters of the titles that [page] shows; that of [shownRom] is for drawing, which then is all that a new selection costs. */
@Composable
private fun rememberLetters(page: LibraryPage, metadata: RomMetadataSnapshot, order: SortingOrder, shownRom: State<Rom?>): LibraryLetters {
    return remember(page, metadata, order, shownRom) {
        fun titleOf(rom: Rom) = metadata.metadataFor(rom).displayTitle(rom)
        LibraryLetters(titleLetters(page.roms.orEmpty().map(::titleOf), order), shown = { shownRom.value?.let { titleLetter(titleOf(it)) } }, at = { place -> page.roms?.getOrNull(place)?.let { titleLetter(titleOf(it)) } })
    }
}

/** Runs [onStart] for a game unless one was started a moment ago. */
@Composable
private fun rememberGameStart(onStart: (Rom) -> Unit): (Rom) -> Unit {
    val currentOnStart by rememberUpdatedState(onStart)
    return remember {
        var lastStart: Long? = null
        { rom ->
            val now = SystemClock.uptimeMillis()
            if (lastStart.let { it == null || now - it >= StartPauseMs }) {
                lastStart = now
                currentOnStart(rom)
            }
        }
    }
}

/** A tap on the game that is shown large, or that has the focus, starts it, and on another one shows that. */
@Composable
private fun rememberGameActions(state: LibraryScreenState, pages: List<LibraryPage>, onPlay: (Rom) -> Unit, onSettings: (Rom) -> Unit): GameActions {
    val currentPages by rememberUpdatedState(pages)
    val currentOnSettings by rememberUpdatedState(onSettings)
    return remember(state, onPlay) {
        GameActions(
            onTap = { rom ->
                val page = currentPages[state.tab.ordinal]
                when (gameTap(page.indexOf(rom.focusKey), state.shownIndex(page))) {
                    GameTap.IGNORE -> Unit
                    GameTap.SELECT -> state.focus.pick(rom.focusKey)
                    GameTap.START -> onPlay(rom)
                }
            },
            onSettings = { currentOnSettings(it) },
        )
    }
}

@Composable
private fun rememberShownInfo(rom: Rom, metadataSnapshot: RomMetadataSnapshot, art: GameArtSource, loadSavedSlots: suspend (Rom) -> SavedSlots?): ShownGameInfo {
    val metadata = metadataSnapshot.metadataFor(rom)
    val tint by rememberTint(rom, art, TerminalTheme.colors.dim)
    val savedSlots by rememberSlotCount(rom, loadSavedSlots)
    return ShownGameInfo(ShownGame(rom, metadata.displayTitle(rom)), metadata, metadataSnapshot.isUnmatched(rom), tint, savedSlots)
}

@Composable
private fun LibraryKeysEffect(keys: LibraryKeys, onPress: (isDirection: Boolean) -> Unit, onAction: (LibraryKeyAction) -> Unit) {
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

@Composable
private fun ShownGameConfirmEffect(keys: LibraryKeys, isActive: () -> Boolean, hasFocusedGame: () -> Boolean, onPress: (isHeld: Boolean) -> Unit) {
    SideEffect {
        keys.confirm = ShownGameConfirm(isActive, hasFocusedGame, onPress)
    }
    DisposableEffect(keys) {
        onDispose { keys.confirm = null }
    }
}

/** Calls [onTouchEnd] when touch mode ends, which is before Android looks for a focus and passes the key on. */
@Composable
private fun TouchEndEffect(keys: LibraryKeys, onTouchEnd: () -> TouchEnd) {
    val view = LocalView.current
    val currentOnTouchEnd by rememberUpdatedState(onTouchEnd)
    // Not a DisposableEffect, which can come before Compose's own listener, and a tile takes the focus only after that one
    LaunchedEffect(view, keys) {
        val listener = ViewTreeObserver.OnTouchModeChangeListener { isInTouchMode ->
            if (!isInTouchMode) {
                keys.touchEnd = currentOnTouchEnd()
                // The key comes at once, if it was one that ended touch mode and Android didn't use it up
                view.post { keys.touchEnd = TouchEnd.AS_USUAL }
            }
        }
        view.viewTreeObserver.addOnTouchModeChangeListener(listener)
        try {
            awaitCancellation()
        } finally {
            view.viewTreeObserver.removeOnTouchModeChangeListener(listener)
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

private fun shownGames(roms: List<Rom>, hasShowAll: Boolean, remembered: String?): ShownGames {
    val keys = roms.mapTo(HashSet()) { it.focusKey }
    return ShownGames(keys, roms.firstOrNull()?.focusKey, hasShowAll, remembered.takeIf { it in keys })
}

/** Carries out the focus's one request, and asks for the shown game when keys come into use and for the same game when the library resumes or shows a new view or order. */
@Composable
private fun LibraryFocusEffects(state: LibraryScreenState, viewMode: RomListViewMode, games: ShownGames?, hasLibrary: Boolean) {
    val focus = state.focus
    val usesKeys = state.usesKeys
    DisposableEffect(focus, hasLibrary) {
        focus.onLibraryChanged(hasLibrary)
        onDispose { }
    }
    LaunchedEffect(usesKeys, hasLibrary) {
        if (usesKeys && hasLibrary) state.onKeysInUse()
    }
    LaunchedEffect(games == null) {
        if (games != null) state.onGamesLoaded()
    }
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
    downloadsCovers: Boolean,
    hasRetroAchievementsWebApiKey: () -> Boolean,
    onClose: () -> Unit,
    onPlay: () -> Unit,
    onSettings: () -> Unit,
    onFixMatch: (rom: Rom, isChange: Boolean) -> Unit,
    onRemoveMatch: (Rom) -> Unit,
    art: GameArtSource,
) {
    val metadata = metadataSnapshot.metadataFor(rom)
    val isChange = metadata.hasRetroAchievementsData || metadata.isManualMatch
    GameDetails(
        rom = rom,
        metadata = metadata,
        isHashUnmatched = metadataSnapshot.isUnmatched(rom),
        downloadsCovers = downloadsCovers,
        hasWebApiKey = remember(rom.uri) { hasRetroAchievementsWebApiKey() },
        onClose = onClose,
        onPlay = onPlay,
        onSettings = onSettings,
        // A ROM with no hash has nothing to store a match under
        matchActions = if (rom.retroAchievementsHash.isBlank()) null else RomMatchActions(
            isChange = isChange,
            onFixOrChange = if (downloadsCovers) ({ onFixMatch(rom, isChange) }) else null,
            onRemove = if (metadata.isManualMatch) ({ onRemoveMatch(rom) }) else null,
        ),
        art = art,
    )
}

@Composable
private fun PreviewScreen(viewMode: RomListViewMode) {
    LibraryPreviewTheme {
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
            art = GameArtSource.Preview,
            loadSavedSlots = { null },
            romMetadata = PreviewRomLibrary.metadataSnapshot,
            downloadsCovers = true,
            hasRetroAchievementsWebApiKey = { true },
            onFixMatch = { _, _ -> },
            onRemoveMatch = { },
            keys = remember { LibraryKeys() },
        )
    }
}

@Preview(widthDp = 1280, heightDp = 720)
@Preview(widthDp = 1280, heightDp = 720, uiMode = UI_MODE_NIGHT_YES)
@Preview(widthDp = 412, heightDp = 915)
@Preview(widthDp = 412, heightDp = 915, uiMode = UI_MODE_NIGHT_YES)
@Preview(widthDp = 915, heightDp = 412, uiMode = UI_MODE_NIGHT_YES)
@Preview(widthDp = 360, heightDp = 640, fontScale = 1.3f)
private annotation class LibraryPreviews

@LibraryPreviews
@Composable
private fun PreviewRomListScreenList() {
    PreviewScreen(RomListViewMode.LIST)
}

@LibraryPreviews
@Preview(widthDp = 640, heightDp = 480, uiMode = UI_MODE_NIGHT_YES)
@Composable
private fun PreviewRomListScreenGrid() {
    PreviewScreen(RomListViewMode.TILES)
}

@LibraryPreviews
@Composable
private fun PreviewRomListScreenArt() {
    PreviewScreen(RomListViewMode.GRID)
}
