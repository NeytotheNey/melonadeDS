package me.magnum.melonds.ui.romlist.ui

import android.net.Uri
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.listSaver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.InputModeManager
import androidx.compose.ui.platform.LocalInputModeManager
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.ui.common.component.romlist.LibraryFocus
import me.magnum.melonds.ui.romlist.LibraryKeyAction
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import me.magnum.melonds.ui.romlist.firstMosaicItem

/** What the library shows around and over its tiles, and where the focus goes when that changes. */
@Stable
class LibraryScreenState(private val inputModeManager: InputModeManager, lastFocusedRomUri: Uri? = null) {
    var isSearchActive by mutableStateOf(false)
        private set
    var searchQuery by mutableStateOf("")
    var filter by mutableStateOf(RomLibraryFilter.ALL)
        private set
    var panel by mutableStateOf<LibraryPanel?>(null)
        private set
    var detailsRomUri by mutableStateOf<Uri?>(null)

    /** The ROM to go back to when the library comes back from what its details or a tile started. */
    var resumeFocusRomUri: Uri? = null

    /** Whether the focus is on its way to the first result; it stays so for a moment, as a search or sort can bring its results later. */
    var isFirstResultWanted by mutableStateOf(false)

    // The ROM that had the focus before the search took it
    private var romUriBeforeSearch: Uri? = null

    val focus = LibraryFocus(lastFocusedRomUri)
    val searchFocusRequester = FocusRequester()

    /** Whether the player uses a controller or keys rather than touch. */
    val usesKeys: Boolean get() = inputModeManager.inputMode == InputMode.Keyboard

    /** Whether a panel or the details cover the library, so nothing in it may take the focus. */
    val isCovered: Boolean get() = panel != null || detailsRomUri != null

    fun openSearch() {
        romUriBeforeSearch = focus.lastRomUri
        isSearchActive = true
    }

    fun closeSearch() {
        isSearchActive = false
        searchQuery = ""
        if (!usesKeys) return
        // Not back to the search field, which is about to go; a ROM that isn't in the list leaves the focus to the open tab
        val romUri = focus.lastRomUri ?: romUriBeforeSearch
        if (romUri != null) returnFocusTo(romUri) else focus.controlsFocusRequester.requestFocus()
    }

    fun openPanel(panel: LibraryPanel) {
        this.panel = panel
    }

    fun closePanel() {
        panel = null
        if (isSearchActive && focus.lastRomUri == null) {
            wantFirstResult()
        } else {
            restoreFocus()
        }
    }

    /** Closes the panel for a new order or filter, whose first game takes the focus. */
    fun showNewResults() {
        panel = null
        wantFirstResult()
    }

    private fun wantFirstResult() {
        if (!usesKeys) return
        // Off the search field, or a search without results would get the keyboard back over it
        if (isSearchActive) focus.controlsFocusRequester.requestFocus()
        isFirstResultWanted = true
    }

    fun chooseFilter(filter: RomLibraryFilter) {
        if (filter == this.filter) {
            closePanel()
        } else {
            this.filter = filter
            showNewResults()
        }
    }

    /** Takes the focus to the tile that [viewMode] shows first, to "Show all" if a filter left none, or back where it was. */
    fun focusFirstResult(roms: List<Rom>, viewMode: RomListViewMode) {
        val first = if (viewMode == RomListViewMode.MOSAIC) firstMosaicItem(roms) { it.lastPlayed?.time } else roms.firstOrNull()
        when {
            first != null -> returnFocusTo(first.uri)
            !focus.showAllFocusRequester.requestFocus() -> restoreFocus()
        }
    }

    fun closeDetails() {
        detailsRomUri?.let { returnFocusTo(it) }
        detailsRomUri = null
    }

    fun returnFocusTo(romUri: Uri) {
        if (usesKeys) {
            focus.pendingRomUri = romUri
        }
    }

    private fun restoreFocus() {
        if (usesKeys) {
            focus.restore()
        }
    }

    /** Does what a controller button stands for; [onStepView] changes the view, and [hasGames] says whether there is anything to view, search or sort. */
    fun onKeyAction(action: LibraryKeyAction, hasGames: Boolean, onStepView: (Int) -> Unit) {
        // These buttons don't end touch mode on their own, as a D-pad does
        if (!usesKeys) inputModeManager.requestInputMode(InputMode.Keyboard)
        if (detailsRomUri != null) return
        when (action) {
            LibraryKeyAction.PREVIOUS_VIEW, LibraryKeyAction.NEXT_VIEW -> if (hasGames && panel == null) {
                onStepView(if (action == LibraryKeyAction.NEXT_VIEW) 1 else -1)
            }
            LibraryKeyAction.SEARCH -> if (hasGames && panel == null) {
                if (isSearchActive) searchFocusRequester.requestFocus() else openSearch()
            }
            LibraryKeyAction.SORT_FILTER -> if (hasGames) togglePanel(LibraryPanel.SORT_FILTER)
            LibraryKeyAction.MORE -> togglePanel(LibraryPanel.MORE)
        }
    }

    // A button closes its own panel and does nothing on the other one
    private fun togglePanel(panel: LibraryPanel) {
        when (this.panel) {
            panel -> closePanel()
            null -> openPanel(panel)
            else -> {}
        }
    }

    companion object {
        fun saver(inputModeManager: InputModeManager) = listSaver<LibraryScreenState, Any?>(
            save = { listOf(it.isSearchActive, it.searchQuery, it.filter, it.panel, it.detailsRomUri, it.resumeFocusRomUri, it.focus.lastRomUri, it.romUriBeforeSearch) },
            restore = { saved ->
                LibraryScreenState(inputModeManager, lastFocusedRomUri = saved[6] as Uri?).apply {
                    isSearchActive = saved[0] as Boolean
                    searchQuery = saved[1] as String
                    filter = saved[2] as RomLibraryFilter
                    panel = saved[3] as LibraryPanel?
                    detailsRomUri = saved[4] as Uri?
                    resumeFocusRomUri = saved[5] as Uri?
                    romUriBeforeSearch = saved[7] as Uri?
                }
            },
        )
    }
}

@Composable
internal fun rememberLibraryScreenState(): LibraryScreenState {
    val inputModeManager = LocalInputModeManager.current
    return rememberSaveable(inputModeManager, saver = LibraryScreenState.saver(inputModeManager)) { LibraryScreenState(inputModeManager) }
}
