package me.magnum.melonds.ui.romlist.ui

import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.InputModeManager
import me.magnum.melonds.ui.common.component.romlist.LibraryFocus
import me.magnum.melonds.ui.common.component.romlist.LibraryFocusStep
import me.magnum.melonds.ui.common.component.romlist.ShownGames
import me.magnum.melonds.ui.common.component.romlist.step
import me.magnum.melonds.ui.romlist.LibraryKeyAction
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import me.magnum.melonds.ui.romlist.TouchEnd
import me.magnum.melonds.ui.romlist.gamesForFocus
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

class LibraryFocusRulesTest {

    private class FakeInput(override var inputMode: InputMode) : InputModeManager {
        override fun requestInputMode(inputMode: InputMode): Boolean {
            this.inputMode = inputMode
            return true
        }
    }

    /** Stands in for the composed library: it has tiles and controls, and runs the request the way the screen does. */
    private class FakeLibrary(lastGame: String? = null, mode: InputMode = InputMode.Keyboard) {
        val input = FakeInput(mode)
        val focus = LibraryFocus(lastGame, ::moveTo) { input.inputMode == InputMode.Keyboard }
        val state = LibraryScreenState(input, focus)
        var games: ShownGames? = null
        var focusedControl: FocusRequester? = null
        private val tiles = HashMap<FocusRequester, String>()

        /** Whether the page with "Show all" is on the screen yet. */
        var isShowAllShown = true

        init {
            listOf(focus.openTabFocusRequester, focus.searchFocusRequester, focus.showAllFocusRequester).forEach(focus::onControlShown)
        }

        private val canTakeFocus get() = state.usesKeys && !state.isCovered

        fun moveTo(control: FocusRequester): Boolean {
            tiles[control]?.let { key ->
                if (canTakeFocus) focusTile(key)
                return canTakeFocus
            }
            val isThere = when (control) {
                focus.searchFocusRequester -> state.isSearchActive
                focus.showAllFocusRequester -> isShowAllShown && games?.let { it.first == null && it.hasShowAll } == true
                else -> true
            }
            if (!isThere || !canTakeFocus) return false
            focus.focusedGame?.let { focus.onGameFocusChanged(it, hasFocus = false) }
            // Compose only tells of a change
            if (focusedControl !== control) {
                leaveControl()
                focusedControl = control
                focus.onControlFocusChanged(control, isFocused = true)
            }
            return true
        }

        private fun leaveControl() {
            focusedControl?.let { focus.onControlFocusChanged(it, isFocused = false) }
            focusedControl = null
        }

        fun focusTile(key: String) {
            leaveControl()
            focus.focusedGame?.let { if (it != key) focus.onGameFocusChanged(it, hasFocus = false) }
            focus.onGameFocusChanged(key, hasFocus = true)
        }

        /** New games reach the screen, whose view then loses the tiles that went. */
        fun show(vararg keys: String, hasShowAll: Boolean = false, isRefreshing: Boolean = false) {
            val gameBefore = focus.lastGame
            games = gamesForFocus(keys.toList(), isRefreshing)?.let { ShownGames(it.toSet(), it.firstOrNull(), hasShowAll) }
            focus.focusedGame?.let { if (it !in keys) focus.onGameFocusChanged(it, hasFocus = false) }
            if (canTakeFocus) focus.keepOn(gameBefore)
            frame()
        }

        fun frame() {
            val request = focus.request ?: return
            focus.carryOut(request, request.step(games, state.usesKeys, state.isCovered))
            focus.wantedGame?.let { focusTile(it.key) }
        }

        /** The settle time passes; while the request waits it doesn't run. */
        fun time() {
            val request = focus.request ?: return
            val step = request.step(games, state.usesKeys, state.isCovered)
            if (step !is LibraryFocusStep.Waiting) focus.settle(request, step)
        }

        fun press() = focus.onKeyPress()

        /** The press that ends touch mode, which Android does before or after the library hears of it, and always before the next frame. */
        fun pressFirstKey(endsTouchModeFirst: Boolean) {
            if (endsTouchModeFirst) input.inputMode = InputMode.Keyboard
            press()
            input.inputMode = InputMode.Keyboard
            // Android's own choice when touch mode ends
            moveTo(focus.openTabFocusRequester)
            state.onKeysInUse()
            frame()
        }

        /** Puts tiles of [keys] on the screen, which can take the focus at once. */
        fun showTiles(vararg keys: String) = keys.forEach { key ->
            val tile = FocusRequester()
            tiles[tile] = key
            focus.onTileShown(key, tile)
        }

        /** Touch mode ends for a key while the library shows [game] large. */
        fun endTouchMode(game: String?): TouchEnd {
            input.inputMode = InputMode.Keyboard
            return state.onTouchModeEnd(game)
        }

        fun openSearch() {
            press()
            state.openSearch()
            moveTo(focus.searchFocusRequester)
        }

        fun openPanel(panel: LibraryPanel = LibraryPanel.MORE) {
            press()
            state.openPanel(panel)
        }
    }

    private fun library(vararg games: String, focused: String? = null) = FakeLibrary().apply {
        show(*games)
        focused?.let { focusTile(it) }
    }

    private fun FakeLibrary.assertFocusOn(game: String) {
        assertEquals(game, focus.focusedGame)
        assertNull(focusedControl)
    }

    private fun FakeLibrary.assertFocusOn(control: FocusRequester) {
        assertSame(control, focusedControl)
        assertNull(focus.focusedGame)
    }

    // The library is covered or its games are still loading

    @Test
    fun newGamesUnderAPanelAskForNothingAndClosingItReturnsToTheGame() {
        val library = library("a", "b", "c", focused = "b")
        library.openPanel()

        library.show("c", "b", "a")

        assertNull(library.focus.request)
        library.state.closePanel()
        library.frame()
        library.assertFocusOn("b")
    }

    @Test
    fun aRequestWaitsUnderTheDetailsWithoutRunningOut() {
        val library = FakeLibrary(lastGame = "b")
        library.state.openDetails("b")
        library.focus.onResume()
        library.show("a", "b")
        assertNull(library.focus.wantedGame)
        library.time()
        assertNotNull(library.focus.request)

        library.state.closeDetails()
        library.frame()
        library.assertFocusOn("b")
    }

    @Test
    fun afterARestartTheFocusWaitsForTheGamesToLoad() {
        val library = FakeLibrary(lastGame = "b")
        library.focus.onResume()
        library.frame()
        library.time()

        library.show("a", "b")

        library.assertFocusOn("b")
    }

    // Keys come into use

    @Test
    fun withKeysAtTheStartTheFocusComesToTheShownGameWithoutAPress() {
        val library = FakeLibrary()
        library.state.onKeysInUse()
        library.focus.onResume()
        library.frame()
        library.time()

        library.show("a", "b")

        library.assertFocusOn("a")
        assertTrue(library.focus.playsGame)
    }

    @Test
    fun theFirstKeyAfterTouchGoesToTheShownGame() {
        listOf(true, false).forEach { endsTouchModeFirst ->
            val library = FakeLibrary(mode = InputMode.Touch)
            library.show("a", "b")
            library.focus.dropRequest()
            library.frame()
            assertNull(library.focus.focusedGame)

            library.pressFirstKey(endsTouchModeFirst)
            library.assertFocusOn("a")
        }

        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b")
        library.focus.pick("b")
        // Another touch, such as a scroll
        library.focus.dropRequest()
        library.pressFirstKey(endsTouchModeFirst = true)
        library.assertFocusOn("b")
    }

    @Test
    fun theFirstKeyAfterTouchGoesOnFromTheShownGameAndTheFocusStaysWhereThatWent() {
        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b", "c")
        library.showTiles("a", "b", "c")
        library.focus.pick("b")

        assertEquals(TouchEnd.ON_SHOWN_GAME, library.endTouchMode("b"))
        library.assertFocusOn("b")
        // The key itself, which nothing may take back
        library.state.onKeyPress(isDirection = true, shownGame = "b")
        library.focusTile("c")
        library.state.onKeysInUse()
        library.frame()
        library.assertFocusOn("c")
    }

    @Test
    fun theFirstKeyAfterTouchCanLeaveTheFirstRowForTheControls() {
        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b")
        library.showTiles("a", "b")

        library.endTouchMode("a")
        library.moveTo(library.focus.openTabFocusRequester)
        library.state.onKeysInUse()
        library.frame()

        library.assertFocusOn(library.focus.openTabFocusRequester)
    }

    @Test
    fun theFirstKeyAfterTouchLeavesAGameThatKeptTheFocusForTheTappedOne() {
        val library = library("a", "b", "c", focused = "a")
        library.showTiles("a", "b", "c")
        library.input.inputMode = InputMode.Touch
        library.focus.pick("b")
        assertEquals(TouchEnd.ON_SHOWN_GAME, library.endTouchMode("b"))
        library.assertFocusOn("b")

        // One that kept it and is shown takes every key as it is
        library.input.inputMode = InputMode.Touch
        library.focus.pick("b")
        assertEquals(TouchEnd.AS_USUAL, library.endTouchMode("b"))
        assertNull(library.focus.request)
    }

    @Test
    fun aShownGameOutOfSightTakesTheFirstKeyAfterTouchToComeBack() {
        val library = library("a", "b", focused = "a")
        library.input.inputMode = InputMode.Touch
        library.focus.show("b")

        assertEquals(TouchEnd.TO_SHOWN_GAME, library.endTouchMode("b"))
        library.state.onKeysInUse()
        library.frame()
        library.assertFocusOn("b")
    }

    @Test
    fun theFirstKeyAfterTouchIsAsUsualUnderAPanelInASearchAndWithoutGames() {
        listOf<FakeLibrary.() -> Unit>({ openPanel() }, { state.openDetails("a") }, { state.openSearch() }).forEach { open ->
            val library = FakeLibrary(mode = InputMode.Touch)
            library.show("a", "b")
            library.showTiles("a", "b")
            library.open()

            assertEquals(TouchEnd.AS_USUAL, library.endTouchMode("a"))
            assertNull(library.focus.focusedGame)
        }

        assertEquals(TouchEnd.AS_USUAL, FakeLibrary(mode = InputMode.Touch).endTouchMode(null))
    }

    @Test
    fun aDirectionGoesOnFromAGameThatIsAboutToTakeTheFocusAndAnotherKeyDoesNot() {
        listOf(true, false).forEach { isDirection ->
            val library = library("a", "b", focused = null)
            library.showTiles("a", "b")
            library.moveTo(library.focus.openTabFocusRequester)
            library.focus.requestShownGame()
            library.focus.carryOut(library.focus.request!!, LibraryFocusStep.Game("a"))

            library.state.onKeyPress(isDirection, shownGame = "a")

            assertNull(library.focus.request)
            if (isDirection) library.assertFocusOn("a") else library.assertFocusOn(library.focus.openTabFocusRequester)
        }
    }

    @Test
    fun aDirectionAtTheStartGoesOnFromTheShownGameAlsoBeforeTheRequestCameToIt() {
        val library = FakeLibrary()
        library.state.onKeysInUse()
        library.showTiles("a", "b")

        library.state.onKeyPress(isDirection = true, shownGame = "a")
        library.assertFocusOn("a")
    }

    @Test
    fun aDirectionWithTheFocusNowhereLeavesTheRequest() {
        val library = FakeLibrary()
        library.state.onKeysInUse()
        library.state.onKeyPress(isDirection = true, shownGame = null)

        library.show("a", "b")
        library.assertFocusOn("a")
    }

    @Test
    fun aDirectionInAPanelDropsWhatWaitsUnderIt() {
        val library = library("a", "b")
        library.openPanel()
        library.focus.requestGame("b")

        library.state.onKeyPress(isDirection = true, shownGame = "b")
        assertNull(library.focus.request)
    }

    @Test
    fun aKeyWhileTheGamesLoadDoesNotKeepTheFocusFromThem() {
        // Android puts the focus on the first control, which isn't the open tab in every layout
        listOf<(LibraryFocus) -> FocusRequester>({ it.openTabFocusRequester }, { it.folderFocusRequester }).forEach { firstControl ->
            val library = FakeLibrary()
            library.focus.onControlShown(library.focus.folderFocusRequester)
            library.state.onKeysInUse()
            library.frame()
            library.moveTo(firstControl(library.focus))
            library.state.onKeyPress(isDirection = true, shownGame = null)
            assertNull(library.focus.request)

            library.show("a", "b")
            library.state.onGamesLoaded()
            library.frame()
            library.assertFocusOn("a")
        }
    }

    @Test
    fun gamesThatAScanBringsLaterLeaveTheFocusOnTheOpenTab() {
        val library = library("a", "b", focused = "a")
        library.state.onGamesLoaded()
        // A tab without games so far
        library.show(isRefreshing = true)
        library.focus.dropRequest()
        library.moveTo(library.focus.openTabFocusRequester)

        library.show("c", isRefreshing = true)
        library.state.onGamesLoaded()
        library.frame()
        library.assertFocusOn(library.focus.openTabFocusRequester)
    }

    @Test
    fun theLoadedGamesLeaveTheFocusOnAControlThePlayerWentTo() {
        val library = FakeLibrary()
        library.focus.onControlShown(library.focus.folderFocusRequester)
        library.state.onKeysInUse()
        library.moveTo(library.focus.openTabFocusRequester)
        library.press()
        library.moveTo(library.focus.folderFocusRequester)

        library.show("a", "b")
        library.state.onGamesLoaded()
        library.frame()
        library.assertFocusOn(library.focus.folderFocusRequester)
    }

    @Test
    fun theFirstKeyInASearchOpenedByTouchLeavesTheFocusInTheField() {
        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b")
        library.state.openSearch()
        library.input.inputMode = InputMode.Keyboard
        library.moveTo(library.focus.searchFocusRequester)
        library.state.onKeysInUse()
        library.frame()

        library.assertFocusOn(library.focus.searchFocusRequester)
    }

    @Test
    fun aPanelOpenedByAButtonAfterTouchClosesToTheShownGame() {
        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b")
        library.press()
        library.state.onKeyAction(LibraryKeyAction.SORT_FILTER, hasGames = true)
        library.state.onKeysInUse()
        library.frame()
        library.press()

        library.state.closePanel()
        library.frame()

        library.assertFocusOn("a")
    }

    @Test
    fun aGamesOwnButtonIsNotTheGame() {
        val focus = library("a", "b", focused = "a").focus
        focus.onGameButtonFocusChanged("a", hasFocus = true)
        assertFalse(focus.playsGame)

        // Down to the button of the next row, whichever row tells first
        focus.onGameButtonFocusChanged("b", hasFocus = true)
        focus.onGameFocusChanged("a", hasFocus = false)
        focus.onGameFocusChanged("b", hasFocus = true)
        assertFalse(focus.playsGame)

        focus.onGameButtonFocusChanged("b", hasFocus = false)
        assertTrue(focus.playsGame)
    }

    @Test
    fun aRequestPlaysOnlyTheGameItBringsTheFocusTo() {
        val library = library("a", "b", focused = "a")
        library.focus.onGameButtonFocusChanged("a", hasFocus = true)
        // Back from the settings that the button opened, which keeps the focus
        library.focus.onResume()
        library.focus.carryOut(library.focus.request!!, LibraryFocusStep.Game("a"))
        assertFalse(library.focus.playsGame)

        library.moveTo(library.focus.openTabFocusRequester)
        library.focus.requestGame("gone")
        library.frame()
        assertFalse(library.focus.playsGame)

        library.focus.requestGame("b")
        library.focus.carryOut(library.focus.request!!, LibraryFocusStep.Game("b"))
        assertTrue(library.focus.playsGame)
    }

    @Test
    fun theSearchButtonAfterTouchLeavesTheFocusToTheFieldAlsoAfterAGame() {
        val library = library("a", "b", focused = "b")
        library.input.inputMode = InputMode.Touch
        library.focus.onGameFocusChanged("b", hasFocus = false)
        library.press()
        library.state.onKeyAction(LibraryKeyAction.SEARCH, hasGames = true)
        // Before the field came to the screen
        library.state.onKeysInUse()
        assertNull(library.focus.request)

        library.moveTo(library.focus.searchFocusRequester)
        library.frame()
        library.assertFocusOn(library.focus.searchFocusRequester)
    }

    @Test
    fun keysInTheFieldAfterATappedResultStayInTheField() {
        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b")
        library.state.openSearch()
        library.focus.onControlFocusChanged(library.focus.searchFocusRequester, isFocused = true)
        library.focus.pick("b")
        // The tap back into the field, which never lost the focus
        library.focus.dropRequest()

        library.input.inputMode = InputMode.Keyboard
        library.state.onKeysInUse()

        assertNull(library.focus.request)
    }

    @Test
    fun aSearchThatOpensAgainGivesItsFieldTheFocusAgain() {
        val focus = FakeLibrary().focus
        focus.onSearchFieldShown()
        focus.onControlFocusChanged(focus.searchFocusRequester, isFocused = false)
        assertFalse(focus.isInSearchField)

        focus.onControlGone(focus.searchFocusRequester)
        assertTrue(focus.isInSearchField)
    }

    @Test
    fun aSearchFieldThatCameInUnderAPanelLeavesTheFirstKeyToTheShownGame() {
        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b")
        library.state.openSearch()
        library.state.openPanel(LibraryPanel.MORE)
        // As after a rotation; the panel keeps the focus
        library.focus.onSearchFieldShown()
        library.state.closePanel()
        library.focus.dropRequest()

        library.input.inputMode = InputMode.Keyboard
        library.state.onKeysInUse()
        library.frame()

        library.assertFocusOn("a")
    }

    @Test
    fun theShownGameTakesAWithoutAFocusOnlyAfterATouchOnAnOpenLibrary() {
        assertFalse(library("a").state.playsWithoutFocus)

        val state = FakeLibrary(mode = InputMode.Touch).state
        assertTrue(state.playsWithoutFocus)
        state.openPanel(LibraryPanel.MORE)
        assertFalse(state.playsWithoutFocus)
        state.closePanel()
        state.openDetails("a")
        assertFalse(state.playsWithoutFocus)
        state.closeDetails()
        state.openSearch()
        assertFalse(state.playsWithoutFocus)
        state.closeSearch()
        assertTrue(state.playsWithoutFocus)
    }

    // What is not on the screen

    @Test
    fun aLibraryThatGoesTakesTheFocusOffItsGame() {
        val library = library("a", "b", focused = "a")
        library.focus.onGameButtonFocusChanged("a", hasFocus = true)
        library.focus.onLibraryChanged(hasLibrary = false)
        assertNull(library.focus.focusedGame)
        assertFalse(library.focus.playsGame)

        library.focus.onLibraryChanged(hasLibrary = true)
        library.state.onKeysInUse()
        library.frame()

        library.assertFocusOn("a")
        assertTrue(library.focus.playsGame)
    }

    @Test
    fun onlyAControlOnTheScreenIsAskedToTakeTheFocus() {
        val asked = mutableListOf<FocusRequester>()
        val focus = LibraryFocus(requestFocus = { asked += it; true })
        val tab = FocusRequester()
        focus.onControlShown(tab)
        focus.onControlFocusChanged(tab, isFocused = true)
        // The tab opens, and takes the open tab's requester
        focus.onControlGone(tab)
        focus.focusLastControl()
        focus.requestFirstResult()
        focus.settle(focus.request!!, LibraryFocusStep.Missing)
        focus.focusSearch()
        assertEquals(emptyList<FocusRequester>(), asked)

        focus.onControlShown(focus.openTabFocusRequester)
        focus.focusLastControl()
        assertEquals(listOf(focus.openTabFocusRequester), asked)
    }

    @Test
    fun aRequesterHandedOnStaysOnTheScreen() {
        val asked = mutableListOf<FocusRequester>()
        val focus = LibraryFocus(requestFocus = { asked += it; true })
        focus.onControlShown(focus.openTabFocusRequester)
        focus.onControlShown(focus.openTabFocusRequester)
        focus.onControlGone(focus.openTabFocusRequester)

        focus.focusOpenTab()

        assertEquals(listOf(focus.openTabFocusRequester), asked)
    }

    @Test
    fun withoutALibraryOnlyTheFolderButtonIsAskedFor() {
        listOf(true, false).forEach { hasButton ->
            val asked = mutableListOf<FocusRequester>()
            val focus = LibraryFocus(requestFocus = { asked += it; true })
            val state = LibraryScreenState(FakeInput(InputMode.Touch), focus)
            focus.onControlShown(focus.openTabFocusRequester)
            focus.requestGame("a")
            val waiting = focus.request!!

            focus.onControlGone(focus.openTabFocusRequester)
            focus.onLibraryChanged(hasLibrary = false)
            if (hasButton) focus.onControlShown(focus.folderFocusRequester)
            assertNull(focus.request)
            focus.settle(waiting, LibraryFocusStep.Missing)
            focus.onResume()
            assertEquals(emptyList<FocusRequester>(), asked)

            state.onKeyAction(LibraryKeyAction.MORE, hasGames = false)
            state.onKeyAction(LibraryKeyAction.MORE, hasGames = false)
            assertNull(focus.request)
            assertEquals(if (hasButton) listOf(focus.folderFocusRequester) else emptyList(), asked)
        }
    }

    // What the player does counts more

    @Test
    fun openingTheSearchDropsARequestForAGameThatIsGone() {
        val library = library("a", "b", focused = "b")
        library.openSearch()
        library.state.closeSearch()
        library.show("a")

        library.openSearch()
        library.time()

        library.assertFocusOn(library.focus.searchFocusRequester)
    }

    @Test
    fun aFocusMoveAPanelAndTheDetailsDropARequest() {
        listOf<(FakeLibrary) -> Unit>({ it.press() }, { it.state.openPanel(LibraryPanel.MORE) }, { it.state.openDetails("a") }, { it.state.changeQuery("x") }).forEach { act ->
            val library = library("a", "b")
            library.focus.requestGame("gone")

            act(library)

            assertNull(library.focus.request)
        }
    }

    @Test
    fun withoutAnyActionAMissingGameLeavesTheFocusToTheOpenTab() {
        val library = library("a", "b", focused = "b")
        library.openSearch()
        library.state.closeSearch()
        library.show("a")
        library.time()

        library.assertFocusOn(library.focus.openTabFocusRequester)
    }

    // Going to the first result

    @Test
    fun aRepeatedRequestIsANewOneThatTheOldOnesTimeCannotEnd() {
        val library = library()
        library.openSearch()
        library.state.goToResults()
        val first = library.focus.request!!

        library.press()
        library.state.goToResults()
        library.focus.settle(first, LibraryFocusStep.Missing)
        library.show("a", "b")

        library.assertFocusOn("a")
    }

    @Test
    fun theSecondDownMovesOnFromTheFirstResult() {
        val library = library("a", "b")
        library.openSearch()
        library.state.goToResults()
        library.frame()

        library.press()
        library.focusTile("b")
        library.frame()
        library.time()

        library.assertFocusOn("b")
    }

    @Test
    fun lateResultsOfAnEditedQueryLeaveTheFocusInTheField() {
        val library = library()
        library.openSearch()
        library.state.goToResults()

        library.state.changeQuery("x")
        library.show("a", "b")

        library.assertFocusOn(library.focus.searchFocusRequester)
    }

    @Test
    fun aNewTabRightAfterGoingToTheResultsKeepsTheGame() {
        val library = library("a", "b")
        library.openSearch()
        library.state.goToResults()
        library.frame()
        library.press()

        library.state.onKeyAction(LibraryKeyAction.NEXT_TAB, hasGames = true)
        library.show("a", "b")
        library.time()

        assertEquals(LibraryTab.DS, library.state.tab)
        library.assertFocusOn("a")
    }

    @Test
    fun aTabWithoutTheGameGivesTheFocusToItsFirstGame() {
        val library = library("ds1", "ds2", "gba1", "gba2", focused = "ds2")
        library.press()
        library.state.onKeyAction(LibraryKeyAction.PREVIOUS_TAB, hasGames = true)
        library.show("gba1", "gba2")
        library.time()

        assertEquals(LibraryTab.GBA, library.state.tab)
        library.assertFocusOn("gba1")
    }

    @Test
    fun aTabWithoutTheGameGoesBackToTheOneItShowedLast() {
        val library = library("ds1", "ds2", focused = "ds2")
        library.press()
        library.state.onKeyAction(LibraryKeyAction.PREVIOUS_TAB, hasGames = true)
        library.games = ShownGames(setOf("gba1", "gba2"), "gba1", hasShowAll = false, remembered = "gba2")
        library.frame()

        library.assertFocusOn("gba2")
    }

    @Test
    fun aTabWithoutGamesGivesTheFocusToShowAllOrTheOpenTab() {
        listOf(true, false).forEach { hasShowAll ->
            val library = library("ds", focused = "ds")
            library.state.chooseTab(LibraryTab.GBA)
            library.show(hasShowAll = hasShowAll)
            library.time()

            library.assertFocusOn(if (hasShowAll) library.focus.showAllFocusRequester else library.focus.openTabFocusRequester)
        }
    }

    @Test
    fun showAllTakesTheFocusWhenItsPageComesLater() {
        val library = library("ds", focused = "ds")
        library.isShowAllShown = false
        library.state.chooseTab(LibraryTab.GBA)
        library.show(hasShowAll = true)
        library.focus.restOnOpenTab()

        library.isShowAllShown = true
        library.focus.onShowAllShown()
        library.time()

        library.assertFocusOn(library.focus.showAllFocusRequester)
    }

    @Test
    fun aSecondTabBeforeTheFirstOnesTilesStillGoesToAGame() {
        val library = library("ds", "gba", focused = "ds")
        library.state.onKeyAction(LibraryKeyAction.NEXT_TAB, hasGames = true)
        library.focus.restOnOpenTab()

        library.press()
        library.state.onKeyAction(LibraryKeyAction.NEXT_TAB, hasGames = true)
        library.show("gba")
        library.time()

        assertEquals(LibraryTab.GBA, library.state.tab)
        library.assertFocusOn("gba")
    }

    @Test
    fun aSecondTabGoesToAGameAlsoWhenAndroidMovedTheFocusToAControlFirst() {
        val library = library("ds", "gba", focused = "ds")
        library.press()
        library.state.onKeyAction(LibraryKeyAction.NEXT_TAB, hasGames = true)
        library.moveTo(library.focus.openTabFocusRequester)

        library.press()
        library.state.onKeyAction(LibraryKeyAction.NEXT_TAB, hasGames = true)
        library.show("gba")

        library.assertFocusOn("gba")
    }

    @Test
    fun onceTheFocusSettlesOnAnEmptyTabTheGameFromBeforeIsForgotten() {
        val library = library("ds", focused = "ds")
        library.state.chooseTab(LibraryTab.GBA)
        library.show()
        library.focus.restOnOpenTab()
        library.time()
        library.assertFocusOn(library.focus.openTabFocusRequester)

        library.state.chooseTab(LibraryTab.ALL)
        library.show("ds")
        library.time()

        assertNull(library.focus.gameForNewTab)
        library.assertFocusOn(library.focus.openTabFocusRequester)
    }

    @Test
    fun aTabChosenFromAControlLeavesTheFocusThere() {
        val library = library("a", "b")
        val control = FocusRequester()
        library.moveTo(control)
        library.state.chooseTab(LibraryTab.DS)
        library.show("b")
        library.time()

        library.assertFocusOn(control)
    }

    @Test
    fun downWorksInASearchOpenedByTouch() {
        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b")
        library.state.openSearch()

        library.state.goToResults()
        library.frame()

        library.assertFocusOn("a")
    }

    @Test
    fun downWithoutResultsGoesToTheOpenTabAtOnce() {
        val library = library()
        library.openSearch()
        library.state.goToResults()
        library.frame()
        library.assertFocusOn(library.focus.openTabFocusRequester)

        library.time()
        library.assertFocusOn(library.focus.openTabFocusRequester)
    }

    @Test
    fun aResultThatComesRightAfterDownStillTakesTheFocus() {
        val library = library()
        library.openSearch()
        library.state.goToResults()
        library.frame()
        library.show("a", "b")
        library.time()

        library.assertFocusOn("a")
    }

    @Test
    fun theSearchKeyWithoutResultsStaysInTheField() {
        val library = library()
        library.openSearch()
        library.state.goToResults(staysInField = true)
        library.frame()
        library.time()

        library.assertFocusOn(library.focus.searchFocusRequester)
    }

    @Test
    fun showAllIsAControlThatAPanelGivesTheFocusBackTo() {
        val library = library("a", "b", focused = "b")
        library.openPanel(LibraryPanel.SORT_FILTER)
        library.state.chooseFilter(RomLibraryFilter.PLAYED)
        library.show(hasShowAll = true)
        library.time()
        library.assertFocusOn(library.focus.showAllFocusRequester)

        library.openPanel()
        library.state.closePanel()
        library.frame()

        assertNull(library.focus.lastGame)
        library.assertFocusOn(library.focus.showAllFocusRequester)
    }

    // Back from somewhere

    @Test
    fun afterAGameTheFocusIsOnItWhetherTheNewOrderComesBeforeOrAfterTheResume() {
        listOf(true, false).forEach { isOrderFirst ->
            val library = library("a", "b", "c", focused = "c")
            library.press()
            library.state.openDetails("c")
            library.state.closeDetails()

            if (isOrderFirst) library.show("c", "a", "b")
            library.focus.onResume()
            library.frame()
            library.time()
            if (!isOrderFirst) library.show("c", "a", "b")

            assertEquals("c", library.focus.wantedGame?.key ?: library.focus.focusedGame)
            library.assertFocusOn("c")
        }
    }

    @Test
    fun theTimeAwayDoesNotCountForARequest() {
        val library = library("a", "b")
        library.focus.requestGame("new")
        val beforeTheGame = library.focus.request!!

        library.focus.onResume()
        library.focus.settle(beforeTheGame, LibraryFocusStep.Missing)
        library.show("new", "a", "b")

        library.assertFocusOn("new")
    }

    @Test
    fun aGamePlayedByTouchWaitsForTheFirstKey() {
        listOf(true, false).forEach { endsTouchModeFirst ->
            val library = FakeLibrary(mode = InputMode.Touch)
            library.show("a", "b")
            library.state.openDetails("b")
            library.state.closeDetails()
            library.focus.onResume()
            library.frame()
            library.time()
            assertNull(library.focus.focusedGame)

            library.pressFirstKey(endsTouchModeFirst)

            library.assertFocusOn("b")
            library.press()
            assertNull(library.focus.request)
        }
    }

    @Test
    fun showAllThatComesWithTheEndOfARefreshStillTakesTheFocus() {
        val library = library("a", "b", focused = "b")
        library.openPanel(LibraryPanel.SORT_FILTER)
        library.state.chooseFilter(RomLibraryFilter.PLAYED)
        library.show(hasShowAll = false, isRefreshing = true)
        library.time()

        library.show(hasShowAll = true)

        library.assertFocusOn(library.focus.showAllFocusRequester)
    }

    @Test
    fun aKeyBeforeTheFirstStepOfARequestMadeInTouchModeKeepsIt() {
        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b")
        library.focus.requestGame("b")

        library.pressFirstKey(endsTouchModeFirst = true)

        library.assertFocusOn("b")
    }

    @Test
    fun theSearchButtonInASearchOpenedByTouchKeepsTheFocusInTheField() {
        val library = FakeLibrary(mode = InputMode.Touch)
        library.show("a", "b")
        library.state.openSearch()
        library.state.openDetails("b")
        library.state.closeDetails()
        library.frame()

        library.press()
        library.state.onKeyAction(LibraryKeyAction.SEARCH, hasGames = true)
        library.frame()
        library.time()

        library.assertFocusOn(library.focus.searchFocusRequester)
    }

    @Test
    fun closingTheSearchDropsARequestThatWaitsForResults() {
        val library = library()
        library.openSearch()
        library.state.goToResults()

        library.state.closeSearch()
        library.show("a", "b")
        library.time()

        library.assertFocusOn(library.focus.openTabFocusRequester)
    }

    @Test
    fun closingTheSearchReturnsToTheGameFromBeforeOrTheResultThatHasTheFocus() {
        val library = library("a", "b", "c", focused = "b")
        library.openSearch()
        library.show("a")
        library.state.closeSearch()
        library.show("a", "b", "c")
        library.assertFocusOn("b")

        library.openSearch()
        library.show("a")
        library.press()
        library.focusTile("a")
        library.state.closeSearch()
        library.show("a", "b", "c")
        library.assertFocusOn("a")
    }

    @Test
    fun aPanelClosedInASearchGoesToTheResultsAndNeverToTheField() {
        val library = library("a", "b")
        library.openSearch()
        library.openPanel()
        library.state.closePanel()
        library.assertFocusOn(library.focus.openTabFocusRequester)
        library.frame()
        library.assertFocusOn("a")

        library.openSearch()
        library.show()
        library.openPanel()
        library.state.closePanel()
        library.frame()
        library.time()
        library.assertFocusOn(library.focus.openTabFocusRequester)
    }

    @Test
    fun aPanelClosedOutsideASearchReturnsToTheControlThatHadTheFocus() {
        val library = library("a", "b")
        val control = FocusRequester()
        library.focus.onControlShown(control)
        library.moveTo(control)
        library.openPanel()
        library.state.closePanel()

        library.assertFocusOn(control)
        assertNull(library.focus.request)
    }

    @Test
    fun aNewSortGoesToItsFirstGameEvenIfTheGamesComeLater() {
        val library = library("a", "b", "c", focused = "b")
        library.openPanel(LibraryPanel.SORT_FILTER)
        library.state.showNewResults()
        library.frame()
        library.assertFocusOn("a")

        library.show("c", "b", "a")
        library.time()

        library.assertFocusOn("c")
    }

    @Test
    fun theFilterInUseChangesNothing() {
        val library = library("a", "b", focused = "b")
        library.openPanel(LibraryPanel.SORT_FILTER)
        library.state.chooseFilter(RomLibraryFilter.ALL)
        library.frame()

        library.assertFocusOn("b")
    }
}
