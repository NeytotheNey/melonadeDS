package me.magnum.melonds.ui.common.crest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class GameTintTest {

    private fun argb(rgb: Int) = 0xFF000000.toInt() or rgb

    /** An icon of 1024 pixels with each color on the given number of them, and the rest transparent. */
    private fun icon(vararg colors: Pair<Int, Int>): IntArray {
        val pixels = colors.flatMap { (color, count) -> List(count) { color } }
        return IntArray(1024) { pixels.getOrElse(it) { 0 } }
    }

    private fun contrast(first: Int, second: Int): Double {
        val (dark, light) = listOf(luminance(first), luminance(second)).sorted()
        return (light + 0.05) / (dark + 0.05)
    }

    private fun assertReadable(tint: Int) {
        assertTrue("%08x on black".format(tint), contrast(tint, argb(0x000000)) >= 7)
        assertTrue("#0a0a0a on %08x".format(tint), contrast(tint, argb(0x0A0A0A)) >= 7)
    }

    @Test
    fun theStrongestColorWinsOverGreyBlackWhiteAndTransparentPixels() {
        val icon = icon(argb(0xFFFFFF) to 300, argb(0x101010) to 300, argb(0x808080) to 200, 0x00FF0000 to 100, argb(0x40C0FF) to 60)

        assertEquals(argb(0x40C0FF), strongestColor(icon))
    }

    @Test
    fun saturationAndCountBothWeigh() {
        // Few vivid pixels beat more dull ones, and many dull ones beat few vivid ones
        assertEquals(argb(0xFF8000), strongestColor(icon(argb(0x7080A0) to 200, argb(0xFF8000) to 60)))
        assertEquals(argb(0x7080A0), strongestColor(icon(argb(0x7080A0) to 900, argb(0xFF8000) to 60)))
    }

    @Test
    fun redsOnBothSidesOfHueZeroCountTogether() {
        val tint = strongestColor(icon(argb(0xFF0010) to 100, argb(0xFF1000) to 100, argb(0x00FF00) to 150))!!

        assertEquals(argb(0xFF0808), tint)
    }

    @Test
    fun anIconWithNoColorHasNoTint() {
        assertNull(iconTint(IntArray(0)))
        assertNull(iconTint(icon(argb(0xFFFFFF) to 500, argb(0x000000) to 500)))
        // Stray pixels don't make a tint
        assertNull(iconTint(icon(argb(0xFFFFFF) to 1000, argb(0xFF0000) to 5)))
    }

    @Test
    fun everyTintIsReadable() {
        val steps = listOf(0x00, 0x33, 0x66, 0x99, 0xCC, 0xFF)
        for (red in steps) for (green in steps) for (blue in steps) {
            assertReadable(readableTint(argb((red shl 16) or (green shl 8) or blue)))
        }
        FALLBACK_TINTS.forEach { assertReadable(it) }
    }

    @Test
    fun aReadableColorStaysAsItIs() {
        assertEquals(argb(0xFFD23D), readableTint(argb(0xFFD23D)))
    }

    @Test
    fun theSeedPicksTheTintOnlyWithoutAnIconColor() {
        assertEquals(argb(0x123456), gameTint(argb(0x123456), "seed"))
        assertEquals(gameTint(null, "seed"), gameTint(null, "seed"))
        assertEquals(FALLBACK_TINTS.toSet(), (0 until 500).map { gameTint(null, "game $it") }.toSet())
    }
}
