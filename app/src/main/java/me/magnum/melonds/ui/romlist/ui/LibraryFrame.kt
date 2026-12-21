package me.magnum.melonds.ui.romlist.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.focusGroup
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import me.magnum.melonds.ui.romlist.libraryOrderLabel

// Sizes in cells
private const val PAGE_PADDING = 8
private const val SECTION_GAP = 4

/** The number of games, which is null while they load, the filter if there is one, and the order; the number first, as a narrow header cuts the end. */
@Composable
internal fun libraryStatus(sortingMode: SortingMode, sortingOrder: SortingOrder, filter: RomLibraryFilter, gameCount: Int?): String {
    return listOfNotNull(
        gameCount?.let { pluralStringResource(R.plurals.rom_library_game_count, it, it) },
        if (filter != RomLibraryFilter.ALL) stringResource(filter.label()) else null,
        stringResource(libraryOrderLabel(sortingMode, sortingOrder).label()),
    ).joinToString(" · ")
}

/** The header or search field, the tabs and the hints around [content], which gets the window insets left for it; null [status] means there is no library yet. */
@Composable
internal fun LibraryFrame(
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
