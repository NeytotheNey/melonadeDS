package me.magnum.melonds.ui.common.component.romlist

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs

class CoverBackdropTest {

    private fun picture(width: Int, height: Int, value: (x: Int, y: Int, channel: Int) -> Int) =
        ByteArray(width * height * 4) { value(it / 4 % width, it / 4 / width, it % 4).toByte() }

    private fun ByteArray.value(index: Int) = this[index].toInt() and 0xFF

    @Test
    fun aPlainPictureStaysAsItIsUpToItsEdges() {
        val plain = picture(5, 3) { _, _, channel -> 60 * channel + 15 }
        assertArrayEquals(plain, blurPixels(plain, 5, 3))
    }

    @Test
    fun aPictureSmallerThanTheBlurIsNoProblem() {
        val pixel = picture(1, 1) { _, _, channel -> 200 + channel }
        assertArrayEquals(pixel, blurPixels(pixel, 1, 1))
    }

    @Test
    fun aDotSpreadsEvenlyToAllSidesInItsOwnChannel() {
        val blurred = blurPixels(picture(17, 17) { x, y, channel -> if (x == 8 && y == 8 && channel == 1) 255 else 0 }, 17, 17)
        fun at(x: Int, y: Int, channel: Int = 1) = blurred.value((y * 17 + x) * 4 + channel)

        assertTrue(at(8, 8) > at(10, 8))
        listOf(at(6, 8), at(8, 6), at(8, 10)).forEach { assertEquals(at(10, 8), it) }
        assertEquals(0, at(8, 8, channel = 0))
        assertEquals(0, at(8, 8, channel = 2))
    }

    @Test
    fun colorsNeverPassTheirAlpha() {
        val half = picture(16, 4) { x, _, channel -> if (x < 8) 0 else if (channel == 0) 254 else 255 }
        val blurred = blurPixels(half, 16, 4)
        for (pixel in 0 until 16 * 4) assertTrue(blurred.value(pixel * 4) <= blurred.value(pixel * 4 + 3))
    }

    @Test
    fun theHardestEdgeBendsTooLittleForAPixelGridToShow() {
        val blurred = blurPixels(picture(64, 1) { x, _, _ -> if (x < 32) 0 else 255 }, 64, 1)
        val row = List(64) { blurred.value(it * 4) }
        // A stretched picture is straight between two pixels, which is off by an eighth of the bend
        val bend = row.windowed(3).maxOf { (left, middle, right) -> abs(left - 2 * middle + right) }
        assertTrue("bend of $bend", bend / 8f < 2f)
    }
}
