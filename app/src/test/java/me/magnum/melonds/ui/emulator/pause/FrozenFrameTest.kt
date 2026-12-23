package me.magnum.melonds.ui.emulator.pause

import androidx.compose.ui.unit.IntSize
import me.magnum.melonds.domain.model.Rect
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class FrozenFrameTest {

    @Test
    fun colorsBecomeAFewGraysFromBlackToWhite() {
        // The alpha the renderer left in a pixel doesn't count
        val pixels = IntArray(256) { it * 0x010101 }

        assertTrue(reduceToGraySteps(pixels))

        assertEquals(0xFF000000.toInt(), pixels.first())
        assertEquals(0xFFFFFFFF.toInt(), pixels.last())
        assertEquals(5, pixels.distinct().size)
        assertEquals(pixels.map { it and 0xFF }.sorted(), pixels.map { it and 0xFF })
    }

    @Test
    fun aPictureOfOneGrayIsNoPicture() {
        assertFalse(reduceToGraySteps(IntArray(16) { 0xFF101010.toInt() }))
    }

    @Test
    fun screensBesideTheMenuShareItsHeight() {
        val boxes = screenBoxes(IntSize(480, 720), 2, stacked = true, gap = 8)

        assertEquals(listOf(0, 364), boxes.map { it.top })
        assertEquals(listOf(356, 720), boxes.map { it.bottom })
        assertEquals(720, screenBoxes(IntSize(480, 720), 1, stacked = true, gap = 8).single().height)
    }

    @Test
    fun aFrameOnTopShowsOneScreenUnlessItIsWideEnoughForTwo() {
        assertEquals(IntSize(412, 236), screenBoxes(IntSize(412, 236), 2, stacked = false, gap = 8).single().size)
        assertEquals(listOf(0, 379), screenBoxes(IntSize(750, 220), 2, stacked = false, gap = 8).map { it.left })
        assertTrue(screenBoxes(IntSize(0, 0), 2, stacked = true, gap = 8).isEmpty())
    }

    @Test
    fun noScreensGetNoBoxesAndAWideAreaTakesTwoAtMost() {
        assertTrue(screenBoxes(IntSize(412, 236), 0, stacked = false, gap = 8).isEmpty())
        assertTrue(screenBoxes(IntSize(750, 220), 0, stacked = false, gap = 8).isEmpty())
        assertTrue(screenBoxes(IntSize(480, 720), 0, stacked = true, gap = 8).isEmpty())
        assertEquals(2, screenBoxes(IntSize(750, 220), 3, stacked = false, gap = 8).size)
    }

    @Test
    fun onlyAScreenWithAnAreaOnTheSurfaceIsCopied() {
        assertEquals(Rect(0, 10, 90, 90), clipToSurface(Rect(-10, 10, 100, 200), 100, 100))
        // Empty but within the surface, as before the layout is measured
        assertNull(clipToSurface(Rect(20, 20, 0, 0), 100, 100))
        assertNull(clipToSurface(Rect(20, 20, 0, 50), 100, 100))
        assertNull(clipToSurface(Rect(100, 0, 50, 50), 100, 100))
        assertNull(clipToSurface(Rect(0, 0, 50, 50), 0, 0))
    }

    @Test
    fun aPictureIsCutToTheShapeOfItsBox() {
        val crop = cropToShape(IntSize(256, 192), IntSize(412, 236))

        assertEquals(256, crop.width)
        assertEquals(147, crop.height)
        assertEquals(22, crop.top)
        assertEquals(IntSize(256, 192), cropToShape(IntSize(256, 192), IntSize(512, 384)).size)
    }
}
