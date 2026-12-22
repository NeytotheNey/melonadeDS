package me.magnum.melonds.utils

import org.junit.Assert.assertEquals
import org.junit.Test

class BitmapUtilsTest {
    @Test
    fun quarterTurnsSwapTheSides() {
        assertEquals(4000 to 2000, BitmapUtils.displayedSize(4000, 2000, 0))
        assertEquals(2000 to 4000, BitmapUtils.displayedSize(4000, 2000, 90))
        assertEquals(4000 to 2000, BitmapUtils.displayedSize(4000, 2000, 180))
        assertEquals(2000 to 4000, BitmapUtils.displayedSize(4000, 2000, 270))
    }

    @Test
    fun sidewaysPictureIsNotSampledBelowTheTargetSize() {
        val (width, height) = BitmapUtils.displayedSize(4000, 2000, 90)

        // The stored size would give 2, which leaves the upright picture 1000 wide on a 2000 wide surface
        assertEquals(1, BitmapUtils.calculateMinimumSampleSize(width, height, 2000, 1000))
        assertEquals(2, BitmapUtils.calculateMinimumSampleSize(4000, 2000, 2000, 1000))
    }
}
