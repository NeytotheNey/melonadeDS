package me.magnum.melonds.ui.romlist

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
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
    fun otherScriptsStay() {
        assertEquals("Покемон", normalizeForSearch("Покемон"))
        assertEquals("포켓몬", java.text.Normalizer.normalize(normalizeForSearch("포켓몬"), java.text.Normalizer.Form.NFC))
        assertEquals("口袋妖怪", normalizeForSearch("口袋妖怪"))
    }

    @Test
    fun aNonLatinQueryFindsItsTitleAndNotOthers() {
        val query = normalizeForSearch("ポケモン")
        assertTrue(query.isNotEmpty())
        assertTrue(normalizeForSearch("ポケットモンスター ブラック").contains(normalizeForSearch("ポケット"), ignoreCase = true))
        assertTrue(normalizeForSearch("ポケモン不思議のダンジョン").contains(query, ignoreCase = true))
        assertFalse(normalizeForSearch("マリオカートDS").contains(query, ignoreCase = true))
    }

    @Test
    fun aCyrillicQueryFindsItsTitle() {
        assertTrue(normalizeForSearch("Тетрис DS").contains(normalizeForSearch("тетрис"), ignoreCase = true))
    }

    @Test
    fun asciiStaysAsItIs() {
        assertEquals("Mario Kart DS (USA).nds", normalizeForSearch("Mario Kart DS (USA).nds"))
    }
}
