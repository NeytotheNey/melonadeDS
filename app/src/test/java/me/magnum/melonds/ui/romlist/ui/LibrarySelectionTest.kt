package me.magnum.melonds.ui.romlist.ui

import androidx.compose.runtime.saveable.SaverScope
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.InputModeManager
import me.magnum.melonds.ui.common.component.romlist.LibraryFocus
import me.magnum.melonds.ui.common.component.romlist.LibraryFocusStep
import me.magnum.melonds.ui.common.component.romlist.ShownGames
import me.magnum.melonds.ui.common.component.romlist.step
import me.magnum.melonds.ui.romlist.LibraryKeyAction
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class LibrarySelectionTest {

    private class FakeInput(override var inputMode: InputMode) : InputModeManager {
        override fun requestInputMode(inputMode: InputMode): Boolean {
            this.inputMode = inputMode
            return true
        }
    }

    private val input = FakeInput(InputMode.Touch)
    private val state = LibraryScreenState(input, LibraryFocus(requestFocus = { true }, usesKeys = { input.inputMode == InputMode.Keyboard }))

    /** What [tab] shows large when it has [games]; the screen tells the state of a selected one, as here. */
    private fun shown(tab: LibraryTab, vararg games: String): String? {
        val game = games.getOrNull(shownPlace(tab, games.toList())) ?: return null
        if (tab == state.tab && game == state.focus.selectedGame) state.rememberSelected(tab, game)
        return game
    }

    private fun shownPlace(tab: LibraryTab, games: List<String>) = state.shownPlace(tab, games.size) { games.indexOf(it) }

    @Test
    fun withoutAChoiceATabShowsItsFirstGame() {
        assertEquals("a", shown(LibraryTab.ALL, "a", "b"))
        assertNull(shown(LibraryTab.ALL))
    }

    @Test
    fun aTouchSelectsAGameThatTheFirstKeyThenGoesTo() {
        state.focus.pick("b")

        assertEquals("b", shown(LibraryTab.ALL, "a", "b"))
        input.inputMode = InputMode.Keyboard
        state.focus.onKeyPress()
        assertEquals(LibraryFocusStep.Game("b"), state.focus.request?.step(ShownGames(setOf("a", "b"), "a", false), usesKeys = true, isCovered = false))
    }

    @Test
    fun theFocusIsTheSelection() {
        state.focus.pick("b")
        state.focus.onGameFocusChanged("a", hasFocus = true)
        assertEquals("a", state.focus.selectedGame)

        state.focus.onControlFocusChanged(state.focus.openTabFocusRequester, isFocused = true)
        assertEquals("a", state.focus.selectedGame)
    }

    @Test
    fun eachTabComesBackToTheGameItShowed() {
        shown(LibraryTab.ALL, "ds1", "ds2", "gba1", "gba2")
        state.chooseTab(LibraryTab.GBA)
        state.focus.pick("gba2")
        shown(LibraryTab.GBA, "gba1", "gba2")
        state.chooseTab(LibraryTab.DS)
        assertEquals("ds1", shown(LibraryTab.DS, "ds1", "ds2"))
        state.focus.pick("ds2")
        shown(LibraryTab.DS, "ds1", "ds2")

        state.chooseTab(LibraryTab.GBA)
        assertEquals("gba2", shown(LibraryTab.GBA, "gba1", "gba2"))
        state.chooseTab(LibraryTab.ALL)
        assertEquals("ds2", shown(LibraryTab.ALL, "ds1", "ds2", "gba1", "gba2"))
    }

    @Test
    fun aNewOrderOrFilterStartsAtItsFirstGameAlsoAfterAResume() {
        listOf<() -> Unit>({ state.showNewResults() }, { state.chooseFilter(RomLibraryFilter.PLAYED) }).forEach { change ->
            state.focus.pick("b")
            shown(LibraryTab.ALL, "a", "b")

            change()
            state.focus.dropRequest()
            state.focus.onResume()

            assertEquals("b", shown(LibraryTab.ALL, "b", "a"))
            assertEquals("c", shown(LibraryTab.ALL, "c", "b", "a"))
        }
    }

    @Test
    fun aSearchStartsAtItsFirstResultAndGivesTheGameFromBeforeBack() {
        state.focus.pick("b")
        shown(LibraryTab.ALL, "a", "b", "c")
        state.openSearch()
        state.focus.onControlFocusChanged(state.focus.searchFocusRequester, isFocused = true)
        assertEquals("b", shown(LibraryTab.ALL, "a", "b", "c"))

        state.changeQuery("x")
        assertEquals("a", shown(LibraryTab.ALL, "a", "b"))
        state.closeSearch()
        assertEquals("b", shown(LibraryTab.ALL, "a", "b", "c"))
    }

    @Test
    fun aResultPickedByTouchStaysAfterTheSearch() {
        state.openSearch()
        state.focus.onControlFocusChanged(state.focus.searchFocusRequester, isFocused = true)
        state.changeQuery("x")
        state.focus.pick("c")
        state.closeSearch()

        assertEquals("c", shown(LibraryTab.ALL, "a", "b", "c"))
    }

    @Test
    fun anEditedQueryForgetsTheResultPickedBefore() {
        listOf<() -> Unit>({ state.focus.onResume() }, { state.openPanel(LibraryPanel.MORE); state.closePanel() }).forEach { comeBack ->
            state.openSearch()
            state.focus.onControlFocusChanged(state.focus.searchFocusRequester, isFocused = true)
            state.changeQuery("x")
            state.focus.pick("c")

            state.changeQuery("xy")
            comeBack()

            assertEquals("a", shown(LibraryTab.ALL, "a", "c"))
            state.closeSearch()
        }
    }

    @Test
    fun closingASearchWhoseQueryWasEditedGivesTheGameFromBeforeBack() {
        state.focus.pick("b")
        state.openSearch()
        state.focus.onControlFocusChanged(state.focus.searchFocusRequester, isFocused = true)
        state.changeQuery("x")
        state.focus.pick("c")
        state.changeQuery("xy")
        state.closeSearch()

        assertEquals("b", shown(LibraryTab.ALL, "a", "b", "c"))
    }

    @Test
    fun aGamePlayedFromTheResultsStaysAfterTheSearch() {
        state.focus.pick("b")
        state.openSearch()
        state.focus.onControlFocusChanged(state.focus.searchFocusRequester, isFocused = true)
        state.changeQuery("x")
        state.goToPlayedGame("c")
        // Back from the game, the field takes the focus again
        state.goToPlayedGame("c")
        state.focus.onControlFocusChanged(state.focus.searchFocusRequester, isFocused = true)

        state.closeSearch()

        assertEquals("c", shown(LibraryTab.ALL, "a", "b", "c"))
    }

    @Test
    fun aGameThatEndsBesideAPickedResultStaysAfterTheSearch() {
        state.openSearch()
        state.focus.onControlFocusChanged(state.focus.searchFocusRequester, isFocused = true)
        state.changeQuery("x")
        state.focus.pick("b")

        state.goToPlayedGame("c")
        state.closeSearch()

        assertEquals("c", shown(LibraryTab.ALL, "a", "b", "c"))
    }

    @Test
    fun startingOverAlsoForgetsTheGameThatWaitedForANewTab() {
        listOf<() -> Unit>({ state.showNewResults() }, { state.changeQuery("x") }).forEach { change ->
            state.focus.pick("b")
            state.focus.restOnOpenTab()

            change()

            assertNull(state.focus.gameForNewTab)
        }
    }

    @Test
    fun onlyATapOnTheShownGameStartsIt() {
        assertEquals(GameTap.START, gameTap(place = 2, shownPlace = 2))
        assertEquals(GameTap.SELECT, gameTap(place = 0, shownPlace = 2))
        assertEquals(GameTap.IGNORE, gameTap(place = -1, shownPlace = 2))
        // An empty tab, with the last one's list still sliding away
        assertEquals(GameTap.IGNORE, gameTap(place = -1, shownPlace = -1))
    }

    @Test
    fun withoutALibraryTheDetailsButtonDoesNothing() {
        state.onKeyAction(LibraryKeyAction.DETAILS, hasGames = false, shownGame = "a")

        assertNull(state.detailsGame)
    }

    @Test
    fun theDetailsButtonOpensTheShownGameButNotOverAPanel() {
        state.onKeyAction(LibraryKeyAction.DETAILS, hasGames = true, shownGame = null)
        assertNull(state.detailsGame)

        state.openPanel(LibraryPanel.MORE)
        state.onKeyAction(LibraryKeyAction.DETAILS, hasGames = true, shownGame = "a")
        assertNull(state.detailsGame)

        state.closePanel()
        state.onKeyAction(LibraryKeyAction.DETAILS, hasGames = true, shownGame = "a")
        assertEquals("a", state.detailsGame)
    }

    @Test
    fun aRestartKeepsTheSelectionAndEachTabsGame() {
        state.focus.pick("ds")
        shown(LibraryTab.ALL, "a", "ds")
        state.rememberSelected(LibraryTab.GBA, "gba2")

        val saver = LibraryScreenState.saver(input)
        val saved = with(saver) { SaverScope { true }.save(state) }!!
        val restored = saver.restore(saved)!!

        assertEquals("ds", restored.focus.selectedGame)
        assertEquals("gba2", restored.rememberedGame(LibraryTab.GBA))
    }
}
