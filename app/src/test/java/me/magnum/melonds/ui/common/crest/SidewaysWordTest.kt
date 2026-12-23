package me.magnum.melonds.ui.common.crest

import org.junit.Assert.assertEquals
import org.junit.Test

class SidewaysWordTest {

    @Test
    fun theLongestWordWinsAndTheFirstOfATie() {
        assertEquals("Phantom", sidewaysWord("The Legend of Zelda: Phantom Tracks"))
        assertEquals("Hourglass", sidewaysWord("The Legend of Zelda: Phantom Hourglass"))
        assertEquals("Golden", sidewaysWord("Golden Sunday"))
    }

    @Test
    fun punctuationGoesAndDigitsStay() {
        assertEquals("Kirbys", sidewaysWord("Kirby's Dream!"))
        assertEquals("2048", sidewaysWord("- 2048 -"))
    }

    @Test
    fun accentsStayAndDontCount() {
        assertEquals("Pokémon", sidewaysWord("Pokémon White Version"))
        // The accent as its own character
        assertEquals("Pokémon", sidewaysWord("Poke\u0301mon Edition"))
    }

    @Test
    fun otherScriptsStay() {
        assertEquals("ポケットモンスター", sidewaysWord("ポケットモンスター ブラック"))
        // A full-width space
        assertEquals("ドラゴンクエスト", sidewaysWord("ドラゴンクエスト　９"))
    }

    @Test
    fun aTitleWithoutLettersIsNotEmpty() {
        assertEquals("!!!", sidewaysWord(" !!! "))
        assertEquals("? ?", sidewaysWord("? ?"))
        // A full-width space and a no-break space
        assertEquals("!!!", sidewaysWord("\u3000!!!\u00A0"))
        assertEquals(" ", sidewaysWord(" "))
        assertEquals("", sidewaysWord(""))
    }
}
