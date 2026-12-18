package me.magnum.melonds.ui.romlist.ui

import androidx.compose.runtime.Composable
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.listSaver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.InputModeManager
import androidx.compose.ui.platform.LocalInputModeManager
import me.magnum.melonds.ui.common.component.romlist.LibraryFocus
import me.magnum.melonds.ui.common.component.romlist.LibraryFocusTarget
import me.magnum.melonds.ui.romlist.LibraryKeyAction
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.RomLibraryFilter

/** What the library shows around and over its tiles, and what that asks of its [focus]. */
@Stable
class LibraryScreenState(
    private val inputModeManager: InputModeManager,
    val focus: LibraryFocus = LibraryFocus(usesKeys = { inputModeManager.inputMode == InputMode.Keyboard }),
) {
    var isSearchActive by mutableStateOf(false)
        private set
    var searchQuery by mutableStateOf("")
        private set
    var tab by mutableStateOf(LibraryTab.ALL)
        private set
    var filter by mutableStateOf(RomLibraryFilter.ALL)
        private set
    var panel by mutableStateOf<LibraryPanel?>(null)
        private set

    /** The game whose details are open. */
    var detailsGame by mutableStateOf<String?>(null)
        private set

    // The game that had the focus before the search took it
    private var gameBeforeSearch: String? = null

    /** Whether the player uses a controller or keys rather than touch. */
    val usesKeys: Boolean get() = inputModeManager.inputMode == InputMode.Keyboard

    /** Whether a panel or the details cover the library, so nothing in it may take the focus. */
    val isCovered: Boolean get() = panel != null || detailsGame != null

    fun openSearch() {
        focus.dropRequest()
        gameBeforeSearch = focus.lastGame
        isSearchActive = true
    }

    fun changeQuery(query: String) {
        focus.dropRequest()
        searchQuery = query
    }

    /** Takes the focus from the search field to the results, also when the search was opened by touch. */
    fun goToResults() {
        useKeys()
        focus.requestFirstResult(staysWithoutResults = true)
    }

    fun closeSearch() {
        // Back can come by gesture or by a key that the library's key path doesn't count
        focus.dropRequest()
        isSearchActive = false
        searchQuery = ""
        val game = focus.lastGame ?: gameBeforeSearch
        // Not back to the search field, which is about to go
        if (game != null) focus.requestGame(game) else if (usesKeys) focus.focusOpenTab()
    }

    fun openPanel(panel: LibraryPanel) {
        focus.dropRequest()
        this.panel = panel
    }

    fun closePanel() {
        panel = null
        val game = focus.lastGame
        when {
            game != null -> focus.requestGame(game)
            isSearchActive -> requestFirstResult()
            usesKeys -> focus.focusLastControl()
        }
    }

    /** Closes the panel for a new order or filter, whose first game takes the focus. */
    fun showNewResults() {
        panel = null
        requestFirstResult()
    }

    private fun requestFirstResult() {
        // Off the search field first, which would bring the keyboard back over the results
        if (isSearchActive && usesKeys) focus.focusOpenTab()
        focus.requestFirstResult()
    }

    fun chooseFilter(filter: RomLibraryFilter) {
        if (filter == this.filter) {
            closePanel()
        } else {
            this.filter = filter
            showNewResults()
        }
    }

    /** Opens [tab]; from a game, the focus stays on it or goes to the first one when the tab doesn't have it. */
    fun chooseTab(tab: LibraryTab) {
        if (tab == this.tab) return
        val game = focus.gameForNewTab
        focus.dropRequest()
        this.tab = tab
        if (game != null) focus.requestGameOrFirstResult(game)
    }

    fun openDetails(game: String) {
        focus.dropRequest()
        detailsGame = game
    }

    fun closeDetails() {
        detailsGame?.let { focus.requestGame(it) }
        detailsGame = null
    }

    /** Does what a controller button stands for; [hasGames] says whether there is anything to view, search or sort. */
    fun onKeyAction(action: LibraryKeyAction, hasGames: Boolean) {
        useKeys()
        if (detailsGame != null) return
        when (action) {
            LibraryKeyAction.PREVIOUS_TAB, LibraryKeyAction.NEXT_TAB -> if (hasGames && panel == null) {
                chooseTab(tab.step(if (action == LibraryKeyAction.NEXT_TAB) 1 else -1))
            }
            LibraryKeyAction.SEARCH -> if (hasGames && panel == null) {
                if (isSearchActive) focus.focusSearch() else openSearch()
            }
            LibraryKeyAction.SORT_FILTER -> if (hasGames) togglePanel(LibraryPanel.SORT_FILTER)
            LibraryKeyAction.MORE -> togglePanel(LibraryPanel.MORE)
        }
    }

    // Not every key ends touch mode on its own
    private fun useKeys() {
        if (!usesKeys) inputModeManager.requestInputMode(InputMode.Keyboard)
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
            save = {
                val requestedGame = (it.focus.request?.target as? LibraryFocusTarget.Game)?.key
                listOf(it.isSearchActive, it.searchQuery, it.filter, it.panel, it.detailsGame, requestedGame ?: it.focus.gameForNewTab, it.gameBeforeSearch, it.tab)
            },
            restore = { saved ->
                // The focus goes back to this game when the library resumes
                LibraryScreenState(inputModeManager, LibraryFocus(lastGame = saved[5] as String?, usesKeys = { inputModeManager.inputMode == InputMode.Keyboard })).apply {
                    isSearchActive = saved[0] as Boolean
                    searchQuery = saved[1] as String
                    filter = saved[2] as RomLibraryFilter
                    panel = saved[3] as LibraryPanel?
                    detailsGame = saved[4] as String?
                    gameBeforeSearch = saved[6] as String?
                    tab = saved[7] as LibraryTab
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
