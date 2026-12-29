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
import me.magnum.melonds.ui.romlist.TouchEnd

/** What a tap on a game does. */
internal enum class GameTap {
    /** For a game that is not in the open tab, whose list may still slide out of sight. */
    IGNORE,
    SELECT,
    START,
}

/** A tap on the game at [place] in the open tab, or -1 when it isn't there, while the one at [shownPlace] is shown large. */
internal fun gameTap(place: Int, shownPlace: Int): GameTap = when {
    place < 0 -> GameTap.IGNORE
    place == shownPlace -> GameTap.START
    else -> GameTap.SELECT
}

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

    // The game that had the focus before the search took it, and the one that was selected
    private var gameBeforeSearch: String? = null
    private var selectedBeforeSearch: String? = null

    // The game last selected in each tab, for when a tab doesn't have the one selected now
    private val selectedByTab = HashMap<LibraryTab, String>()

    // Whether a library button ends touch mode, which then has its own place for the focus
    private var isButtonEndingTouch = false

    // Whether the end of touch mode put the focus on the shown game already
    private var isOnShownGame = false

    private var didGamesLoad = false

    /** Whether the player uses a controller or keys rather than touch. */
    val usesKeys: Boolean get() = inputModeManager.inputMode == InputMode.Keyboard

    /** Whether a panel or the details cover the library, so nothing in it may take the focus. */
    val isCovered: Boolean get() = panel != null || detailsGame != null

    /** Whether A goes to the shown game without a focus, which a touch leaves nowhere: with nothing over the library and no search open. */
    val playsWithoutFocus: Boolean get() = !usesKeys && !isCovered && !isSearchActive

    /** The place in [page] of the game it shows large, or -1 when it has no games. */
    internal fun shownIndex(page: LibraryPage): Int = shownPlace(page.tab, page.roms.orEmpty().size, page::indexOf)

    /** The place among [tab]'s [count] games of the selected one, else of the last one selected in the tab, else of its first. */
    internal fun shownPlace(tab: LibraryTab, count: Int, placeOf: (String) -> Int): Int {
        val selected = focus.selectedGame?.let(placeOf) ?: -1
        if (selected >= 0) return selected
        val remembered = selectedByTab[tab]?.let(placeOf) ?: -1
        return if (remembered >= 0) remembered else if (count == 0) -1 else 0
    }

    /** The game last selected in [tab]. */
    fun rememberedGame(tab: LibraryTab): String? = selectedByTab[tab]

    fun rememberSelected(tab: LibraryTab, game: String) {
        selectedByTab[tab] = game
    }

    fun openSearch() {
        focus.dropRequest()
        gameBeforeSearch = focus.lastGame
        selectedBeforeSearch = focus.selectedGame
        isSearchActive = true
    }

    fun changeQuery(query: String) {
        focus.dropRequest()
        searchQuery = query
        focus.startOver()
        selectedByTab.clear()
    }

    /** Takes the focus from the search field to the results, also when the search was opened by touch; without any it goes to the open tab, or with [staysInField] nowhere. */
    fun goToResults(staysInField: Boolean = false) {
        useKeys()
        focus.requestFirstResult(staysWithoutResults = staysInField)
    }

    fun closeSearch() {
        // Back can come by gesture or by a key that the library's key path doesn't count
        focus.dropRequest()
        isSearchActive = false
        searchQuery = ""
        selectedByTab.clear()
        if (focus.lastGame == null) focus.show(selectedBeforeSearch)
        val game = focus.lastGame ?: gameBeforeSearch
        // Not back to the search field, which is about to go
        if (game != null) focus.requestGame(game) else if (usesKeys) focus.focusOpenTab()
    }

    /** Goes to a [game] that starts or just ended, which then also stays when a search closes. */
    fun goToPlayedGame(game: String) {
        if (isSearchActive) {
            gameBeforeSearch = game
            selectedBeforeSearch = game
        }
        focus.pick(game)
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
        selectedByTab.clear()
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
        if (game != null) focus.requestInNewTab(game)
    }

    fun openDetails(game: String) {
        focus.dropRequest()
        detailsGame = game
    }

    fun closeDetails() {
        val game = detailsGame ?: return
        detailsGame = null
        focus.requestGame(game)
    }

    /** Does what a controller button stands for; [hasGames] says whether there is anything to view, search or sort, and [shownGame] is the one the open tab shows large. */
    fun onKeyAction(action: LibraryKeyAction, hasGames: Boolean, shownGame: String? = null) {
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
            LibraryKeyAction.DETAILS -> if (hasGames && panel == null) shownGame?.let(::openDetails)
            LibraryKeyAction.MORE -> togglePanel(LibraryPanel.MORE)
        }
    }

    /** Keys come into use, at the start or after touch: the focus goes to the shown game, as Android leaves it nowhere or on the first control. */
    fun onKeysInUse() {
        if (isOnShownGame) {
            isOnShownGame = false
            return
        }
        if (focus.request == null && focus.focusedGame == null && !(isSearchActive && focus.isInSearchField)) focus.requestShownGame()
    }

    /** Touch mode ends, and Android has yet to pass the key on: with a focus on the [shownGame] it does, while it uses the key up if it has to find one itself. */
    fun onTouchModeEnd(shownGame: String?): TouchEnd {
        isOnShownGame = false
        if (isButtonEndingTouch || isCovered || isSearchActive || shownGame == null) return TouchEnd.AS_USUAL
        val hadFocus = focus.focusedGame == shownGame
        isOnShownGame = focus.focusGameNow(shownGame)
        if (!isOnShownGame) focus.requestShownGame()
        return if (hadFocus) TouchEnd.AS_USUAL else if (isOnShownGame) TouchEnd.ON_SHOWN_GAME else TouchEnd.TO_SHOWN_GAME
    }

    /** A key press while the open tab shows [shownGame] large. */
    fun onKeyPress(isDirection: Boolean, shownGame: String?) {
        if (isDirection && !isCovered) focus.onDirection(shownGame) else focus.onKeyPress()
    }

    /** The games are there, of which only the first time counts: a key press while they loaded dropped the request for the shown one, but had nowhere else to go. */
    fun onGamesLoaded() {
        if (didGamesLoad) return
        didGamesLoad = true
        if (usesKeys && !isCovered && !isSearchActive && focus.request == null && focus.isAtStart) focus.requestShownGame()
    }

    // Not every key ends touch mode on its own
    private fun useKeys() {
        if (usesKeys) return
        isButtonEndingTouch = true
        inputModeManager.requestInputMode(InputMode.Keyboard)
        isButtonEndingTouch = false
        focus.forgetControl()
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
                listOf(it.isSearchActive, it.searchQuery, it.filter, it.panel, it.detailsGame, requestedGame ?: it.focus.gameForNewTab, it.gameBeforeSearch, it.tab, it.focus.selectedGame, it.selectedBeforeSearch, it.selectedByTab)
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
                    focus.show(saved[8] as String?)
                    selectedBeforeSearch = saved[9] as String?
                    (saved[10] as Map<*, *>).forEach { (tab, game) -> selectedByTab[tab as LibraryTab] = game as String }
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
