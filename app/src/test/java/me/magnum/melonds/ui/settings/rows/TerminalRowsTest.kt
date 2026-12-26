package me.magnum.melonds.ui.settings.rows

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.roundToInt

class TerminalRowsTest {
    @Test
    fun aSliderReachesBothEndsAndEveryStep() {
        assertEquals(0, sliderValueAt(-0.2f, 0, 256, 1))
        assertEquals(256, sliderValueAt(1.3f, 0, 256, 1))
        val values = (0..256).map { sliderValueAt(it / 256f, 0, 256, 1) }
        assertEquals((0..256).toList(), values)
    }

    @Test
    fun aSliderStaysOnItsSteps() {
        assertEquals(60, sliderValueAt(0.61f, 0, 100, 5))
        assertEquals(65, sliderValueAt(0.63f, 0, 100, 5))
        assertEquals(1, sliderValueAt(0f, 1, 60, 1))
        assertEquals(60, sliderValueAt(1f, 1, 60, 1))
    }

    @Test
    fun aScrollThatStartsOnASliderIsNotADrag() {
        assertEquals(SliderTouch.UNDECIDED, sliderTouch(dx = 8f, dy = -8f, slop = 8))
        assertEquals(SliderTouch.SCROLL, sliderTouch(dx = 3f, dy = -9f, slop = 8))
        assertEquals(SliderTouch.SCROLL, sliderTouch(dx = 12f, dy = 12f, slop = 8))
        assertEquals(SliderTouch.DRAG, sliderTouch(dx = -9f, dy = 3f, slop = 8))
        assertEquals(SliderTouch.DRAG, sliderTouch(dx = 20f, dy = 12f, slop = 8))
    }

    @Test
    fun choicesShareTheRoomAndOnlyWrapBetweenWords() {
        assertEquals(listOf(80, 70, 150), boxWidths(wanted = listOf(70, 60, 140), least = listOf(70, 60, 90), room = 300))
        assertEquals(listOf(70, 60, 120), boxWidths(wanted = listOf(70, 60, 140), least = listOf(70, 60, 90), room = 250))
        assertEquals(listOf(50, 50, 50), boxWidths(wanted = listOf(70, 60, 140), least = listOf(70, 60, 90), room = 150))
    }

    @Test
    fun aControlGoesUnderATitleItWouldSqueeze() {
        assertTrue(fitsBeside(width = 590, control = 288, gap = 12, minText = 150))
        assertTrue(fitsBeside(width = 450, control = 288, gap = 12, minText = 150))
        assertFalse(fitsBeside(width = 449, control = 288, gap = 12, minText = 150))
    }

    @Test
    fun aShrunkWordFitsWithItsLettersRoundedToWholePixels() {
        // RETROACHIEVEMENTS in the mono font, whose letters are 0.6em wide
        val widthAt = { size: Float -> 17f * (size * 0.6f).roundToInt() }
        assertEquals(29f, fittingTextSize(34.125f, 302, widthAt))
        assertEquals(29f, fittingTextSize(44.3625f, 302, widthAt))
        assertEquals(1f, fittingTextSize(34.125f, -10, widthAt))
    }
}
