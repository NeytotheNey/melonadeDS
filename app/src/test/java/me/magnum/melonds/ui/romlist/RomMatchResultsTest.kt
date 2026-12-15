package me.magnum.melonds.ui.romlist

import me.magnum.melonds.domain.model.rom.RomSystem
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
        assertEquals(games, currentResults(loaded, RomSystem.DS, "plumber", GameSearch(games, RomSystem.DS, "plumber", games)))
        assertEquals(emptyList<RAGameListEntry>(), currentResults(loaded, RomSystem.DS, "zzz", GameSearch(games, RomSystem.DS, "zzz", emptyList())))
    }

    @Test
    fun resultsOfAnEarlierQueryAreNotShown() {
        assertNull(currentResults(loaded, RomSystem.DS, "plumber ds", GameSearch(games, RomSystem.DS, "plumber", games)))
    }

    @Test
    fun resultsFromAnotherListAreNotShown() {
        val otherList = listOf(RAGameListEntry(2, "Super Plumber DSi", 78, null))

        assertNull(currentResults(loaded, RomSystem.DS, "plumber", GameSearch(otherList, RomSystem.DS, "plumber", otherList)))
    }

    @Test
    fun aReloadIntoAnEqualListKeepsTheResults() {
        val reloaded = GameListState.Loaded(games.toList())

        assertEquals(games, currentResults(reloaded, RomSystem.DS, "plumber", GameSearch(games, RomSystem.DS, "plumber", games)))
    }

    @Test
    fun nothingIsShownBeforeTheFirstSearchOrWithoutAList() {
        assertNull(currentResults(loaded, RomSystem.DS, "plumber", null))
        assertNull(currentResults(GameListState.Loading, RomSystem.DS, "plumber", GameSearch(games, RomSystem.DS, "plumber", games)))
    }

    @Test
    fun resultsForAnotherSystemAreNotShown() {
        assertNull(currentResults(loaded, RomSystem.GBA, "plumber", GameSearch(games, RomSystem.DS, "plumber", games)))
    }
}
