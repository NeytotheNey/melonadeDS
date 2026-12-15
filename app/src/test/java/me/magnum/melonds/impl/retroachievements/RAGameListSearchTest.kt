package me.magnum.melonds.impl.retroachievements

import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.rcheevosapi.model.RAGameListEntry
import org.junit.Assert.assertEquals
import org.junit.Test

class RAGameListSearchTest {

    private fun game(id: Long, title: String, consoleId: Int = 18) = RAGameListEntry(id, title, consoleId, null)

    private val games = listOf(
        game(1, "Pokémon Black Version"),
        game(2, "~Hack~ Pokémon Blaze Black"),
        game(3, "Super Plumber DS"),
        game(4, "Pokémon Black Version 2"),
        game(5, "Picture Puzzle", consoleId = 78),
    )

    private fun search(query: String, limit: Int = 10) = searchGameList(games, query, limit).map { it.gameId }

    @Test
    fun everyWordMustBeInTheTitleIgnoringCaseAndAccents() {
        assertEquals(listOf(1L, 4L, 2L), search("POKEMON black"))
        assertEquals(listOf(2L), search("blaze pokemon"))
    }

    @Test
    fun titlesThatStartWithTheQueryComeFirst() {
        assertEquals(listOf(1L, 4L, 2L), search("pokemon"))
    }

    @Test
    fun punctuationIsIgnored() {
        assertEquals(listOf(4L), search("pokémon: black version-2"))
    }

    @Test
    fun aBlankQueryFindsNothing() {
        assertEquals(emptyList<Long>(), search("  "))
        assertEquals(emptyList<Long>(), search("~"))
    }

    @Test
    fun resultsStopAtTheLimit() {
        assertEquals(listOf(1L), search("pokemon", limit = 1))
    }

    @Test
    fun dsiGamesAreSearchedToo() {
        assertEquals(listOf(5L), search("puzzle"))
    }

    @Test
    fun aGameListedTwiceIsFoundOnce() {
        val twice = games + game(1, "Pokémon Black Version", consoleId = 78)

        assertEquals(listOf(1L, 4L, 2L), searchGameList(twice, "pokemon", 10).map { it.gameId })
    }

    @Test
    fun aDsRomCanBeADsOrDsiGameAndAGbaRomOnlyAGbaGame() {
        val mixed = games + game(6, "Pocket Monsters Ruby", consoleId = 5)

        assertEquals(listOf(1L, 2L, 3L, 4L, 5L), gamesOfSystem(mixed, RomSystem.DS).map { it.gameId })
        assertEquals(listOf(6L), gamesOfSystem(mixed, RomSystem.GBA).map { it.gameId })
    }
}
