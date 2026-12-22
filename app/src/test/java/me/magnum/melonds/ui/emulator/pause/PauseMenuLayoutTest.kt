package me.magnum.melonds.ui.emulator.pause

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.unit.dp
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PauseMenuLayoutTest {

    @Test
    fun theDrawnSizesComeOutAsDrawn() {
        val landscape = pauseMenuLayout(1280.dp, 720.dp)
        assertEquals(480f, landscape.frameExtent.value, 0.01f)
        assertEquals(530f, landscape.bodyStart.value, 0.01f)
        assertEquals(142f, landscape.resumeHeight.value, 0.01f)

        val portrait = pauseMenuLayout(412.dp, 915.dp)
        assertEquals(236f, portrait.frameExtent.value, 0.01f)
        assertEquals(128f, portrait.resumeHeight.value, 0.01f)
    }

    @Test
    fun theSpaceDecidesTheLayout() {
        assertTrue(pauseMenuLayout(1280.dp, 960.dp).sideBySide)
        assertTrue(pauseMenuLayout(915.dp, 412.dp).sideBySide)
        assertFalse(pauseMenuLayout(750.dp, 880.dp).sideBySide)
        assertFalse(pauseMenuLayout(500.dp, 412.dp).sideBySide)
    }

    @Test
    fun resumeAndTheTitleStayInTheSpace() {
        for ((width, height) in listOf(600 to 330, 915 to 412, 960 to 540, 1280 to 960, 1920 to 1080)) {
            val layout = pauseMenuLayout(width.dp, height.dp)
            assertTrue(layout.resumeOverlap < layout.frameExtent)
            // The title's box is 12 of its font's pixels tall, 0.66 of its size
            assertTrue(layout.titleTop + layout.titleSize * 0.66f < layout.bodyTop)
            assertTrue(layout.bodyStart + layout.bodyEnd + 250.dp < width.dp)
            assertTrue(layout.bodyTop + layout.resumeHeight < height.dp)
        }
    }

    @Test
    fun slotCardsFillTheRoomWithinTheirLimits() {
        // Two rows in the room for them, a room too tall and one too low
        assertEquals(146f, slotCardHeight(177.dp, 2, 300.dp).value, 0.01f)
        assertEquals(172.75f, slotCardHeight(177.dp, 2, 900.dp).value, 0.01f)
        assertEquals(110f, slotCardHeight(177.dp, 3, (-20).dp).value, 0.01f)
        assertEquals(100f, slotCardHeight(80.dp, 3, 90.dp).value, 0.01f)
    }

    @Test
    fun theAimStaysAtTheStartOfAnItem() {
        val position = Offset(100f, 20f)
        val size = Size(800f, 140f)

        assertEquals(Rect(100f, 20f, 500f, 160f), aimBounds(position, size, 0.5f, isRtl = false))
        assertEquals(Rect(500f, 20f, 900f, 160f), aimBounds(position, size, 0.5f, isRtl = true))
        assertEquals(Rect(100f, 20f, 900f, 160f), aimBounds(position, size, 1f, isRtl = true))
    }

    @Test
    fun everyButtonGetsAPlace() {
        assertEquals(listOf(3, 2), actionRows(5, wide = true))
        assertEquals(listOf(2, 2, 1), actionRows(5, wide = false))
        for (count in 0..5) {
            assertEquals(count, actionRows(count, wide = true).sum())
            assertEquals(count, actionRows(count, wide = false).sum())
        }
    }
}
