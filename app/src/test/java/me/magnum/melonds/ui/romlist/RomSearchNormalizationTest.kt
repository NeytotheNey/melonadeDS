package me.magnum.melonds.ui.romlist

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class RomSearchNormalizationTest {

    @Test
    fun accentsAreRemoved() {
        assertEquals("Pokemon Noire", normalizeForSearch("Pokémon Noire"))
        assertEquals("Ecole", normalizeForSearch("École"))
    }

    @Test
    fun aNameWithAccentsMatchesAQueryWithout() {
        assertTrue(normalizeForSearch("Pokémon Platine").contains(normalizeForSearch("pokemon"), ignoreCase = true))
    }

    @Test
    fun charactersWithNoAsciiFormAreDropped() {
        assertEquals(" DS", normalizeForSearch("ポケモン DS"))
    }

    @Test
    fun asciiStaysAsItIs() {
        assertEquals("Mario Kart DS (USA).nds", normalizeForSearch("Mario Kart DS (USA).nds"))
    }
}
