package me.magnum.melonds.ui.common.component.romlist

import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import me.magnum.melonds.domain.model.rom.Rom

val LocalLibraryFocus = staticCompositionLocalOf<LibraryFocus?> { null }

/** The game whose tile is to take the focus; a new object each time, so that asking again for the same game counts. */
class WantedGame(val key: String)

/** Where the library's focus is, and the one request that may move it without the player; games go by their ROM's URI; [usesKeys] tells touch mode apart. */
@Stable
class LibraryFocus(
    lastGame: String? = null,
    private val requestFocus: (FocusRequester) -> Boolean = { it.requestFocus() },
    private val usesKeys: () -> Boolean = { true },
) {
    /** On the open tab, the way back up to the controls from the first row of tiles. */
    val openTabFocusRequester = FocusRequester()
    val searchFocusRequester = FocusRequester()

    /** On the button that takes a filter back, in place of a first tile when the filter leaves no games. */
    val showAllFocusRequester = FocusRequester()

    /** On the button that picks a folder, in place of the tabs and games when there is no library. */
    val folderFocusRequester = FocusRequester()

    // Those of the controls on the screen, the only ones that can be asked; twice while a control hands its requester on
    private val shownControls = mutableListOf<FocusRequester>()
    private var hasLibrary = true

    // Those of the open tab's tiles that are there, by game
    private val tiles = HashMap<String, FocusRequester>()

    var request by mutableStateOf<LibraryFocusRequest?>(null)
        private set

    /** Set while [request] comes to a tile that is in the list. */
    var wantedGame by mutableStateOf<WantedGame?>(null)
        private set

    /** The game whose tile, or a button on it, had the focus last, or null when a control had it. */
    var lastGame = lastGame
        private set

    /** The game the library shows large: the one the focus came to last, or that a touch picked; null leaves it to the open tab. */
    var selectedGame by mutableStateOf(lastGame)
        private set

    // The game that had the focus before a new tab, until a tile of that tab has it or the player moves on
    private var restingGame: String? = null

    /** The game that a new tab goes on from: [lastGame], or while the focus rests on a tab, the one from before that tab. */
    val gameForNewTab: String? get() = lastGame ?: restingGame

    /** The game whose tile, or a button on it, has the focus now. */
    var focusedGame: String? = null
        private set

    private var hasFocusedGame by mutableStateOf(false)

    // The game with a button of its own that has the focus
    private var buttonGame by mutableStateOf<String?>(null)

    /** Whether A plays a game: the one that has the focus itself and not on a button of it, or that takes it in a moment. */
    val playsGame: Boolean get() = if (hasFocusedGame) buttonGame == null else wantedGame != null

    // Null while keys never brought the focus to one
    private var lastControl: FocusRequester? = null

    private var focusedControl: FocusRequester? = null

    // Whether the open search field asked for the focus yet, which it does once, when it comes to the screen
    private var didSearchAsk = false

    /** For an open search: whether its field has the focus or is about to take it. */
    val isInSearchField: Boolean get() = focusedControl === searchFocusRequester || !didSearchAsk

    // Whether the focus went from one control to another
    private var didChangeControl = false

    /** Whether the player has yet to choose a place for the focus: it is nowhere, on the control that Android picked, or on the open tab. */
    val isAtStart: Boolean get() = focusedGame == null && (focusedControl == null || focusedControl === openTabFocusRequester || !didChangeControl)

    // What [request] came to last; before its first step, WaitForKeys in touch mode, else null
    private var currentStep: LibraryFocusStep? = null

    fun onGameFocusChanged(key: String, hasFocus: Boolean) {
        if (hasFocus) {
            focusedGame = key
            lastGame = key
            selectedGame = key
            restingGame = null
        } else if (focusedGame == key) {
            focusedGame = null
            onGameButtonFocusChanged(key, hasFocus = false)
        }
        hasFocusedGame = focusedGame != null
    }

    fun onGameButtonFocusChanged(key: String, hasFocus: Boolean) {
        if (hasFocus) buttonGame = key else if (buttonGame == key) buttonGame = null
    }

    fun onControlFocusChanged(control: FocusRequester, isFocused: Boolean) {
        if (isFocused) {
            focusedControl = control
            lastGame = null
            // With a request, Android moved the focus here as the old tab's tiles went
            if (request == null) restingGame = null
            if (lastControl != null && lastControl !== control) didChangeControl = true
            lastControl = control
        } else if (focusedControl === control) {
            focusedControl = null
        }
    }

    fun onControlShown(control: FocusRequester) {
        shownControls += control
    }

    fun onControlGone(control: FocusRequester) {
        shownControls -= control
        if (control in shownControls) return
        onControlFocusChanged(control, isFocused = false)
        if (control === searchFocusRequester) didSearchAsk = false
    }

    fun onTileShown(key: String, tile: FocusRequester) {
        tiles[key] = tile
    }

    fun onTileGone(key: String, tile: FocusRequester) {
        tiles.remove(key, tile)
    }

    /** Takes whether there are games and tabs at all; without them nothing is asked for but the button that picks a folder. */
    fun onLibraryChanged(hasLibrary: Boolean) {
        this.hasLibrary = hasLibrary
        // The other page has other controls
        lastControl = null
        if (!hasLibrary) {
            focusedGame?.let { onGameFocusChanged(it, hasFocus = false) }
            dropRequest()
            startOver()
        }
    }

    /** Shows [key] without any claim to the focus. */
    fun show(key: String?) {
        selectedGame = key
    }

    /** Forgets the game from before, so that new results start at their first one and nothing brings it back later. */
    fun startOver() {
        lastGame = null
        restingGame = null
        selectedGame = null
    }

    /** Takes a game picked by touch or played, which the focus goes to once keys are in use. */
    fun pick(key: String) {
        lastGame = key
        restingGame = null
        requestGame(key)
    }

    fun requestGame(key: String) {
        selectedGame = key
        start(LibraryFocusRequest(LibraryFocusTarget.Game(key)))
    }

    /** Takes the focus from [game] to a new tab, where it goes to the same game or the first one. */
    fun requestInNewTab(game: String) {
        restingGame = game
        start(LibraryFocusRequest(LibraryFocusTarget.GameOrFirstResult(game)))
    }

    /** Asks for the game that the open tab shows large, also when its games are still to come. */
    fun requestShownGame() = start(LibraryFocusRequest(LibraryFocusTarget.GameOrFirstResult(selectedGame)))

    /** Asks for the first result; with [staysWithoutResults] the focus stays where it is when there is none, instead of going to the open tab. */
    fun requestFirstResult(staysWithoutResults: Boolean = false) {
        startOver()
        start(LibraryFocusRequest(LibraryFocusTarget.FirstResult, staysWithoutResults))
    }

    /** Keeps the focus on [key] through a new order or view, unless a request already says where it goes. */
    fun keepOn(key: String?) {
        if (request == null && key != null) {
            requestGame(key)
        }
    }

    /** Asks again after the library was away, since the time it was away doesn't count. */
    fun onResume() {
        val waiting = request
        if (waiting != null) start(LibraryFocusRequest(waiting.target, waiting.staysWithoutResults)) else keepOn(lastGame)
    }

    /** For anything the player does, which is worth more than what was asked for before. */
    fun dropRequest() {
        request = null
        wantedGame = null
        currentStep = null
    }

    /** Puts the focus on the tile of [key] at once, in place of any request, so that a key press can go on from there; false when the tile isn't there. */
    fun focusGameNow(key: String): Boolean {
        if (focusedGame != key && tiles[key]?.let(requestFocus) != true) return false
        dropRequest()
        return true
    }

    /** For a direction, which goes on from a game that is about to take the focus, as the [shownGame] is when a request asks for that; with the focus nowhere it has nothing to move, and the request stays. */
    fun onDirection(shownGame: String?) {
        val request = request ?: return
        val next = wantedGame?.key ?: shownGame?.takeIf { request.target is LibraryFocusTarget.GameOrFirstResult }
        if (next != null && focusGameNow(next)) return
        if (focusedGame != null || focusedControl != null) onKeyPress()
    }

    /** Drops the request for a key press, unless that press is what it waits for, as the one that ends touch mode is. */
    fun onKeyPress() {
        if (currentStep != LibraryFocusStep.WaitForKeys) {
            dropRequest()
        }
    }

    fun carryOut(request: LibraryFocusRequest, step: LibraryFocusStep) {
        if (request !== this.request) return
        currentStep = step
        wantedGame = if (step is LibraryFocusStep.Game) WantedGame(step.key) else null
        if (step == LibraryFocusStep.ShowAll) {
            focusControl(showAllFocusRequester)
        } else if (step == LibraryFocusStep.Missing && request.target == LibraryFocusTarget.FirstResult && !request.staysWithoutResults) {
            // At once, and a result that still comes takes it from there
            focusOpenTab()
        }
    }

    /** For a "Show all" that comes to the screen after the request did. */
    fun onShowAllShown() {
        if (currentStep == LibraryFocusStep.ShowAll) {
            focusControl(showAllFocusRequester)
        }
    }

    /** Ends a request that had its time, with the focus on the open tab if it didn't get where it was to go. */
    fun settle(request: LibraryFocusRequest, step: LibraryFocusStep) {
        if (request !== this.request || step is LibraryFocusStep.Waiting) return
        dropRequest()
        val isDone = when (step) {
            is LibraryFocusStep.Game -> focusedGame == step.key
            LibraryFocusStep.ShowAll -> focusedGame == null && lastControl === showAllFocusRequester
            LibraryFocusStep.Missing -> request.staysWithoutResults
        }
        if (!isDone) {
            restingGame = null
            focusOpenTab()
        }
    }

    fun focusOpenTab() {
        focusControl(openTabFocusRequester)
    }

    /** Rests the focus on the open tab until its page's tiles come, so that yet another tab can go on from the same game. */
    fun restOnOpenTab() {
        val game = gameForNewTab
        focusOpenTab()
        restingGame = game
    }

    /** For the player's own way to the search field, which no request may take the focus from. */
    fun focusSearch() {
        dropRequest()
        focusControl(searchFocusRequester)
    }

    /** For the search field when it comes to the screen; what covers the library then keeps the focus. */
    fun onSearchFieldShown() {
        focusControl(searchFocusRequester)
        didSearchAsk = true
    }

    fun focusFolderButton() {
        focusControl(folderFocusRequester)
    }

    /** Goes back to the control that had the focus, or to the shown game if none had it. */
    fun focusLastControl() {
        val control = lastControl
        if (control == null) requestShownGame() else if (!focusControl(control)) focusOpenTab()
    }

    /** For the end of touch mode by a controller button, when Android puts the focus on the first control without the player. */
    fun forgetControl() {
        lastControl = null
    }

    // Compose can only warn about a requester that is on nothing
    private fun focusControl(control: FocusRequester): Boolean = control in shownControls && requestFocus(control)

    private fun start(request: LibraryFocusRequest) {
        dropRequest()
        if (!hasLibrary) {
            focusFolderButton()
            return
        }
        this.request = request
        // A key can come before the first step, and in touch mode that key is what the request waits for
        if (!usesKeys()) currentStep = LibraryFocusStep.WaitForKeys
    }
}

/** Lets a control take the library's focus through [requester], and get it back from [LibraryFocus.focusLastControl]. */
@Composable
internal fun Modifier.libraryControlFocus(requester: FocusRequester): Modifier {
    val libraryFocus = LocalLibraryFocus.current
    DisposableEffect(libraryFocus, requester) {
        libraryFocus?.onControlShown(requester)
        onDispose { libraryFocus?.onControlGone(requester) }
    }
    return focusRequester(requester).onFocusChanged {
        libraryFocus?.onControlFocusChanged(requester, it.isFocused)
    }
}

/** Tells [LocalLibraryFocus] when the focus is on this ROM's tile or on one of its buttons. */
@Composable
internal fun Modifier.reportsRomFocus(rom: Rom): Modifier {
    val libraryFocus = LocalLibraryFocus.current
    return onFocusChanged {
        libraryFocus?.onGameFocusChanged(rom.focusKey, it.hasFocus)
    }
}

/** Tells [LocalLibraryFocus] when the focus is on a button of this ROM's tile. */
@Composable
internal fun Modifier.reportsRomButtonFocus(rom: Rom): Modifier {
    val libraryFocus = LocalLibraryFocus.current
    return onFocusChanged {
        libraryFocus?.onGameButtonFocusChanged(rom.focusKey, it.isFocused)
    }
}

/** The requester for a ROM's tile, which asks for focus when [LocalLibraryFocus] wants this ROM, unless one of its buttons has it. */
@Composable
internal fun rememberReturningFocusRequester(rom: Rom): FocusRequester {
    val focusRequester = remember { FocusRequester() }
    val libraryFocus = LocalLibraryFocus.current
    val key = rom.focusKey
    DisposableEffect(libraryFocus, key) {
        libraryFocus?.onTileShown(key, focusRequester)
        onDispose { libraryFocus?.onTileGone(key, focusRequester) }
    }
    // Only the wanted game's tile recomposes
    val wantedGame by remember(libraryFocus, key) { derivedStateOf { libraryFocus?.wantedGame?.takeIf { it.key == key } } }
    LaunchedEffect(wantedGame) {
        if (wantedGame != null && libraryFocus?.focusedGame != key) {
            focusRequester.requestFocus()
        }
    }
    return focusRequester
}

/** What [LibraryFocus] knows a ROM by. */
internal val Rom.focusKey: String get() = uri.toString()
