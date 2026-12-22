package me.magnum.melonds.ui.emulator.pause

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.terminal.TerminalHint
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

    // What is left for the open tab: under the title, the header line and the tabs, over the hints
    private fun roomForTab(height: Dp, layout: PauseMenuLayout): Dp = height - layout.bodyTop - 18.dp - 44.dp - 25.dp - layout.gap * 4

    private fun barWidth(width: Dp, layout: PauseMenuLayout): Dp = width - layout.bodyStart - layout.bodyEnd

    private fun gameTab(width: Dp, height: Dp, labels: List<String>): Pair<GameTabHeights, Dp> {
        val layout = pauseMenuLayout(width, height)
        val bar = barWidth(width, layout)
        var first = 0
        val minButtons = actionRows(labels.size, bar >= 400.dp).map { count ->
            labels.subList(first, first + count).maxOf { minActionHeight(it, (bar - 8.dp * (count - 1)) / count, 1f) }.also { first += count }
        }
        val room = roomForTab(height, layout)
        return fitGameTab(room, layout.resumeHeight, minButtons, (bar - 24.dp) / 4, 90.dp) to room
    }

    @Test
    fun theDrawnWindowKeepsItsHeights() {
        val layout = pauseMenuLayout(1280.dp, 720.dp)
        assertEquals(150f, layout.bodyTop.value, 0.1f)
        assertEquals(168f, layout.titleSize.value, 0.01f)
        assertEquals(12f, layout.gap.value, 0.01f)

        val (heights, _) = gameTab(1280.dp, 720.dp, listOf("Save state", "Load state", "Rewind", "Exit game"))
        assertEquals(142f, heights.resume.value, 0.01f)
        assertEquals(listOf(60f, 60f), heights.buttons.map { it.value })
        assertEquals(145f, heights.card.value, 2f)
        assertEquals(88f, fitMenuRow(layout.rowHeight, roomForTab(720.dp, layout)).value, 0.01f)
    }

    @Test
    fun theWholeGameTabFitsTheDuosLowerScreen() {
        val games = listOf(
            listOf("Save state", "Load state", "Swap screens", "Exit game"),
            listOf("Save state", "Load state", "Rewind", "Swap screens", "Exit game"),
            listOf("Save state", "Load state", "Rewind", "Move to other screen", "Exit game"),
        )
        for (labels in games) {
            val (heights, room) = gameTab(640.dp, 480.dp, labels)
            assertTrue("$labels", heights.aboveCards + heights.card <= room)
            assertTrue(heights.resume >= 48.dp)
            assertTrue(heights.buttons.all { it >= 44.dp })
            assertTrue(heights.card >= 90.dp)
        }
    }

    @Test
    fun theOtherTabsFitTheDuosLowerScreen() {
        val layout = pauseMenuLayout(640.dp, 480.dp)
        val room = roomForTab(480.dp, layout)

        // Four rows, of which the overlay's summary takes a second line
        val row = fitMenuRow(layout.rowHeight, room)
        assertTrue(row >= 58.dp)
        assertTrue(row * 3 + maxOf(row, 76.dp) <= room)

        val slotRoom = room - 54.dp
        val card = slotGridCardHeight((barWidth(640.dp, layout) - 8.dp) / 2, 5, slotRoom)
        assertTrue(card * 2 + 16.dp + SCROLL_PEEK <= slotRoom + 0.1f.dp)
        assertTrue(card >= 100.dp)
    }

    @Test
    fun aGridThatFitsHasNoPeek() {
        assertEquals(slotCardHeight(177.dp, 3, 382.dp), slotGridCardHeight(177.dp, 3, 382.dp))
    }

    @Test
    fun tabLabelsStayWhole() {
        for ((width, height) in listOf(600 to 480, 640 to 360, 640 to 480, 915 to 412, 1280 to 720)) {
            val bar = barWidth(width.dp, pauseMenuLayout(width.dp, height.dp))
            assertTrue((bar - 18.dp) / 4 - 16.dp >= monoWidth("SYSTEM".length, 13f, 0.06f, 1f))
        }
        assertFalse(tabStepsFit(barWidth(640.dp, pauseMenuLayout(640.dp, 480.dp)), 4, 6, 1f))
        assertTrue(tabStepsFit(barWidth(915.dp, pauseMenuLayout(915.dp, 412.dp)), 4, 6, 1f))
    }

    @Test
    fun hintsGiveWayBeforeTheyWrap() {
        val hints = listOf(
            TerminalHint("Y", "Delete", shown = false), TerminalHint("A", "Select"), TerminalHint("B", "Back"),
            TerminalHint("L R", "Tabs"), TerminalHint("START", "Resume"),
        )

        assertEquals(hints, fitHints(hints, listOf("START", "L R"), 730.dp, 1f))
        assertEquals(listOf("Y", "A", "B", "L R"), fitHints(hints, listOf("START"), 355.dp, 1f).map { it.key })
        assertEquals(listOf("Y", "A", "B"), fitHints(hints, listOf("START", "L R"), 220.dp, 1f).map { it.key })
    }

    @Test
    fun aLongActionGetsTheHeightForTwoLines() {
        assertEquals(44.dp, minActionHeight("Swap screens", 173.5.dp, 1f))
        assertEquals(50.dp, minActionHeight("Move to other screen", 173.5.dp, 1f))
        assertEquals(44.dp, minActionHeight("Move to other screen", 361.dp, 1f))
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
