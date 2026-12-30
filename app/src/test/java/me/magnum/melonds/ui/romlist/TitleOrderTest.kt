package me.magnum.melonds.ui.romlist

import me.magnum.melonds.domain.model.SortingOrder
import org.junit.Assert.assertEquals
import org.junit.Test

class TitleOrderTest {

    private fun sorted(titles: List<String>, order: SortingOrder = SortingOrder.ASCENDING): List<String> {
        return titles.mapIndexed { index, title -> title to TitlePlace(title, id = "$index") }.sortedByTitle(order)
    }

    @Test
    fun aTitleGoesUnderItsFirstLetterWithoutAccents() {
        assertEquals('P', titleLetter("Pokémon"))
        assertEquals('E', titleLetter("École"))
        assertEquals('E', titleLetter("e\u0301cole"))
        assertEquals('Z', titleLetter("zelda"))
    }

    @Test
    fun anythingElseIsUnderTheNumberSign() {
        listOf("1636 - Pokemon", "!Game", "[BIOS]", "ポケモン", "Тетрис", "\uD83C\uDFAE Game", "", " Game").forEach { assertEquals(it, '#', titleLetter(it)) }
    }

    @Test
    fun allOfTheNumberSignComesBeforeA() {
        // A bracket comes after Z on its own, and other scripts too
        assertEquals(listOf("1080", "[BIOS]", "ポケモン", "Advance Wars", "Zelda"), sorted(listOf("Zelda", "ポケモン", "[BIOS]", "Advance Wars", "1080")))
    }

    @Test
    fun caseAndAccentsDoNotCount() {
        assertEquals(listOf("pokemon Black", "Pokémon Diamond", "POKEMON Platinum"), sorted(listOf("POKEMON Platinum", "Pokémon Diamond", "pokemon Black")))
    }

    @Test
    fun descendingIsTheExactReverseAlsoOfTitlesThatAreAlike() {
        val games = listOf("Zelda" to "1", "pokémon" to "2", "Pokemon" to "3", "7" to "4").map { (title, id) -> id to TitlePlace(title, id) }
        assertEquals(listOf("4", "2", "3", "1"), games.sortedByTitle(SortingOrder.ASCENDING))
        assertEquals(listOf("1", "3", "2", "4"), games.sortedByTitle(SortingOrder.DESCENDING))
        assertEquals(games.sortedByTitle(SortingOrder.ASCENDING), games.reversed().sortedByTitle(SortingOrder.ASCENDING))
    }

    @Test
    fun theLettersFollowTheGames() {
        val titles = listOf("Zelda", "[BIOS]", "École", "advance", "Earthbound", "1080")
        SortingOrder.entries.forEach { order ->
            assertEquals(sorted(titles, order).map(::titleLetter).distinct(), titleLetters(titles, order))
        }
        assertEquals(listOf('#', 'A', 'E', 'Z'), titleLetters(titles, SortingOrder.ASCENDING))
    }
}
