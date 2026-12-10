package me.magnum.melonds.ui.romlist

import me.magnum.melonds.ui.romlist.RomMatchViewModel.GameListState
import me.magnum.rcheevosapi.model.RAGameListEntry
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class RomMatchResultsTest {

    private val games = listOf(RAGameListEntry(1, "Super Plumber DS", 18, null))
    private val loaded = GameListState.Loaded(games)

    @Test
    fun resultsOfTheCurrentQueryInTheCurrentListAreShown() {
        assertEquals(games, currentResults(loaded, "plumber", GameSearch(games, "plumber", games)))
        assertEquals(emptyList<RAGameListEntry>(), currentResults(loaded, "zzz", GameSearch(games, "zzz", emptyList())))
    }

    @Test
    fun resultsOfAnEarlierQueryAreNotShown() {
        assertNull(currentResults(loaded, "plumber ds", GameSearch(games, "plumber", games)))
    }

    @Test
    fun resultsFromAnotherListAreNotShown() {
        val otherList = listOf(RAGameListEntry(2, "Super Plumber DSi", 78, null))

        assertNull(currentResults(loaded, "plumber", GameSearch(otherList, "plumber", otherList)))
    }

    @Test
    fun aReloadIntoAnEqualListKeepsTheResults() {
        val reloaded = GameListState.Loaded(games.toList())

        assertEquals(games, currentResults(reloaded, "plumber", GameSearch(games, "plumber", games)))
    }

    @Test
    fun nothingIsShownBeforeTheFirstSearchOrWithoutAList() {
        assertNull(currentResults(loaded, "plumber", null))
        assertNull(currentResults(GameListState.Loading, "plumber", GameSearch(games, "plumber", games)))
    }
}
