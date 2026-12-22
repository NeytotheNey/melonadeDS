package me.magnum.melonds.impl.cheats

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class GbaCheatCodeTest {

    @Test
    fun gameSharkPairsBecomeOneLineEach() {
        assertEquals(
            listOf("12345678 9ABCDEF0", "0FEDCBA9 87654321"),
            GbaCheatCode.lines("12345678 9ABCDEF0 0FEDCBA9 87654321"),
        )
    }

    @Test
    fun codeBreakerLineHasAFourDigitValue() {
        assertEquals(listOf("82025BC8 03E7", "12345678 9ABCDEF0"), GbaCheatCode.lines("82025BC8 03E7\n12345678 9ABCDEF0"))
    }

    @Test
    fun rawLinesTakeOneTwoOrFourBytes() {
        assertEquals(
            listOf("02000000:01", "02000000:0102", "02000000:01020304"),
            GbaCheatCode.lines("02000000:01 02000000:0102 02000000:01020304"),
        )
    }

    @Test
    fun lowerCaseIsUpperCased() {
        assertEquals(listOf("0200ABCD:FF", "abcdef01 2345".uppercase()), GbaCheatCode.lines("0200abcd:ff abcdef01 2345"))
    }

    @Test
    fun plusAndLineBreaksSeparateParts() {
        assertEquals(listOf("02000000:01", "12345678 9ABC"), GbaCheatCode.lines("02000000:01+12345678+9ABC"))
        assertEquals(listOf("12345678 9ABCDEF0"), GbaCheatCode.lines("  12345678\n\n9ABCDEF0  "))
    }

    @Test
    fun aRawValueOfThreeBytesIsRefused() {
        assertNull(GbaCheatCode.lines("02000000:010203"))
    }

    @Test
    fun aLoneAddressIsRefused() {
        assertNull(GbaCheatCode.lines("12345678"))
        assertNull(GbaCheatCode.lines("12345678 9ABCDEF0 12345678"))
    }

    @Test
    fun shortOrNonHexPartsAreRefused() {
        assertNull(GbaCheatCode.lines("1234"))
        assertNull(GbaCheatCode.lines("1234567 89ABCDEF"))
        assertNull(GbaCheatCode.lines("12345678 9ABCDEFG"))
        assertNull(GbaCheatCode.lines("12345678 9ABCD"))
        assertNull(GbaCheatCode.lines("12345678:"))
    }

    @Test
    fun anEmptyCodeIsRefused() {
        assertNull(GbaCheatCode.lines(""))
        assertNull(GbaCheatCode.lines(" \n+ "))
    }

    @Test
    fun atMost256Lines() {
        val atLimit = List(GbaCheatCode.MAX_LINES) { "02000000:01" }.joinToString(" ")
        assertEquals(GbaCheatCode.MAX_LINES, GbaCheatCode.lines(atLimit)?.size)
        assertNull(GbaCheatCode.lines("$atLimit 02000000:01"))
    }
}
