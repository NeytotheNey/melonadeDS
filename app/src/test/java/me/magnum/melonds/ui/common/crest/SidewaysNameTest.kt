package me.magnum.melonds.ui.common.crest

import org.junit.Assert.assertEquals
import org.junit.Test

class SidewaysNameTest {

    @Test
    fun theWholeNameStaysWithItsPunctuation() {
        assertEquals("The Legend of Zelda: Phantom Hourglass", sidewaysName("The Legend of Zelda: Phantom Hourglass"))
        assertEquals("Kirby's Dream!", sidewaysName("Kirby's Dream!"))
    }

    @Test
    fun theNameIsOneLine() {
        // A line break, a full-width space and a no-break space
        assertEquals("Mario Kart DS", sidewaysName(" Mario\n Kart\u3000DS\u00A0"))
        assertEquals("", sidewaysName(" "))
    }

    @Test
    fun accentsGo() {
        assertEquals("Pokemon White", sidewaysName("Pokémon White"))
        // The accent as its own character
        assertEquals("Pokemon White", sidewaysName("Poke\u0301mon White"))
    }

    @Test
    fun theMarksOfOtherScriptsStay() {
        assertEquals("ポケットモンスター ブラック", sidewaysName("ポケットモンスター　ブラック"))
        assertEquals("한글", sidewaysName("한글"))
    }

    @Test
    fun aVeryLongTitleIsCutAtAWholeCharacter() {
        assertEquals(200, sidewaysName("a".repeat(5000)).length)
        assertEquals("a".repeat(199), sidewaysName("a".repeat(199) + "\uD842\uDFB7"))
    }
}
