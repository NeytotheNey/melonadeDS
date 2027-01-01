package me.magnum.melonds.ui.emulator.launch

import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntRect
import androidx.compose.ui.unit.IntSize
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

// Where the glide has the halves at the end of their move, 0.42 without it
private const val MOVED = 0.3262f

class LaunchCardLayoutTest {

    private val size = IntSize(1280, 720)
    private val card = IntRect(460, 180, 820, 540)
    private val left = LaunchArea(LaunchDisplay.MAIN, IntRect(20, 112, 632, 571))
    private val right = LaunchArea(LaunchDisplay.MAIN, IntRect(648, 112, 1260, 571))

    private fun pieces(progress: Float, areas: List<LaunchArea>, display: LaunchDisplay = LaunchDisplay.MAIN) = launchPieces(progress, display, size, areas, 24)

    @Test
    fun theCardStaysClosedUntilTheScreensAreKnown() {
        assertEquals(listOf(LaunchPiece(LaunchPart.WHOLE, card)), pieces(0f, listOf(left, right)))
        assertEquals(listOf(LaunchPiece(LaunchPart.WHOLE, card)), pieces(0.6f, emptyList()))
        assertTrue(pieces(0.6f, emptyList(), LaunchDisplay.SECOND).isEmpty())
    }

    @Test
    fun theHalvesGoTheDrawnWay() {
        val areas = listOf(left, right)

        assertEquals(listOf(card.copy(bottom = 360), card.copy(top = 360)), pieces(LAUNCH_HOLD_END, areas).map { it.rect })
        assertEquals(listOf(IntRect(436, 180, 796, 360), IntRect(484, 360, 844, 540)), pieces(0.2f, areas).map { it.rect })
        assertEquals(listOf(IntRect(146, 180, 506, 360), IntRect(774, 360, 1134, 540)), pieces(MOVED, areas).map { it.rect })
        assertEquals(listOf(left.rect, right.rect), pieces(LAUNCH_OPEN_END, areas).map { it.rect })
        assertEquals(listOf(left.rect, right.rect), pieces(1f, areas).map { it.rect })
    }

    @Test
    fun theHalvesSlowDownOverTheMoveAndTheGrowAsOne() {
        val edges = (0..10).map { pieces(0.2f + it * 0.05f, listOf(left, right)).first().rect.left }

        // Linear, the edge would be at 132 at the middle
        assertTrue(edges[5] < 100)
        assertSlowsDown(edges.map { -it.toFloat() })
    }

    @Test
    fun screensUnderEachOtherPullTheHalvesUpAndDown() {
        val top = LaunchArea(LaunchDisplay.MAIN, IntRect(400, 0, 880, 360))
        val bottom = LaunchArea(LaunchDisplay.MAIN, IntRect(400, 360, 880, 720))

        val moved = pieces(MOVED, listOf(top, bottom)).map { it.rect }

        assertEquals(listOf(card.left, card.left), moved.map { it.left })
        assertEquals(listOf(180, 540), moved.map { it.center.y })
    }

    @Test
    fun swappedScreensCrossNothing() {
        val moved = pieces(0.2f, listOf(right, left))

        assertEquals(LaunchPart.TOP, moved.first().part)
        assertEquals(484, moved.first().rect.left)
    }

    @Test
    fun oneScreenGetsTheWholeCard() {
        val area = LaunchArea(LaunchDisplay.MAIN, IntRect(100, 0, 1180, 720))

        assertEquals(listOf(LaunchPiece(LaunchPart.WHOLE, card)), pieces(LAUNCH_HOLD_END, listOf(area)))
        assertEquals(listOf(LaunchPiece(LaunchPart.WHOLE, area.rect)), pieces(LAUNCH_OPEN_END, listOf(area)))
        assertEquals(listOf(LaunchPiece(LaunchPart.WHOLE, area.rect)), pieces(1f, listOf(area)))
        assertTrue(pieces(0.5f, listOf(area), LaunchDisplay.SECOND).isEmpty())
    }

    @Test
    fun oneScreenGlidesFromTheHoldOn() {
        val area = LaunchArea(LaunchDisplay.MAIN, IntRect(100, 0, 1180, 720))
        val edges = (0..10).map { pieces(LAUNCH_HOLD_END + it * 0.052f, listOf(area)).single().rect.left }

        // Linear, the edge would be at 280 at the middle
        assertTrue(edges[5] < 200)
        assertSlowsDown(edges.map { -it.toFloat() })
    }

    @Test
    fun eachDisplayGrowsItsOwnHalfInPlace() {
        val second = LaunchArea(LaunchDisplay.SECOND, IntRect(0, 0, 1280, 720))
        val areas = listOf(left, second)

        assertEquals(listOf(LaunchPiece(LaunchPart.TOP, card.copy(bottom = 360))), pieces(MOVED, areas))
        assertEquals(listOf(LaunchPiece(LaunchPart.BOTTOM, card.copy(top = 360))), pieces(MOVED, areas, LaunchDisplay.SECOND))
        assertEquals(second.rect, pieces(1f, areas, LaunchDisplay.SECOND).single().rect)
    }

    @Test
    fun theCardClosesWhereTheGameShows() {
        val expected = listOf(left, right)
        val nearby = listOf(left.copy(rect = left.rect.translate(3, -2)), right)
        val swapped = listOf(right, left)

        // The views have no place yet, a little off, not opened yet, nothing expected
        assertEquals(expected, launchClosingAreas(expected, emptyList(), hasOpened = true))
        assertEquals(nearby, launchClosingAreas(expected, nearby, hasOpened = true))
        assertEquals(swapped, launchClosingAreas(expected, swapped, hasOpened = false))
        assertEquals(expected, launchClosingAreas(emptyList(), expected, hasOpened = false))
    }

    @Test
    fun aCardThatOpenedTowardOtherPlacesIsCut() {
        val expected = listOf(left, right)

        assertTrue(launchClosingAreas(expected, listOf(right, left), hasOpened = true).isEmpty())
        assertTrue(launchClosingAreas(expected, listOf(left), hasOpened = true).isEmpty())
        assertTrue(launchClosingAreas(expected, listOf(left, right.copy(display = LaunchDisplay.SECOND)), hasOpened = true).isEmpty())
        assertTrue(launchClosingAreas(emptyList(), emptyList(), hasOpened = false).isEmpty())
    }

    @Test
    fun theHalvesShareOneCrestAtTheHinge() {
        val side = launchCrestSide(size)
        val whole = launchCrestOffset(LaunchPiece(LaunchPart.WHOLE, card), side)

        assertEquals(320, side)
        assertEquals(IntOffset(480, 200), whole)
        assertEquals(whole, launchCrestOffset(LaunchPiece(LaunchPart.TOP, card.copy(bottom = 360)), side))
        assertEquals(whole, launchCrestOffset(LaunchPiece(LaunchPart.BOTTOM, card.copy(top = 360)), side))
        // An odd side, whose halves still meet
        assertEquals(
            launchCrestOffset(LaunchPiece(LaunchPart.TOP, card.copy(bottom = 360)), 321),
            launchCrestOffset(LaunchPiece(LaunchPart.BOTTOM, card.copy(top = 360)), 321),
        )
    }

    @Test
    fun aHalfAloneOnItsDisplayStandsStillUntilItGrows() {
        val areas = listOf(left, LaunchArea(LaunchDisplay.SECOND, IntRect(0, 0, 1280, 720)))

        listOf(0.18f, 0.2f, 0.3f, MOVED).forEach { assertEquals(pieces(0.18f, areas), pieces(it, areas)) }
    }

    @Test
    fun thePiecesCloseOnlyOnceTheyAreInPlace() {
        assertEquals(0f, launchClosedShare(LAUNCH_OPEN_END), 0f)
        assertEquals(1f, launchClosedShare(1f), 0f)
    }

    @Test
    fun theClosingSlowsDown() {
        val shares = (0..10).map { launchClosedShare(LAUNCH_OPEN_END + it * 0.03f) }

        assertTrue(shares[5] > 0.7f)
        assertSlowsDown(shares)
    }

    /** Each of the equal time steps between [positions] goes on, by less than the one before. */
    private fun assertSlowsDown(positions: List<Float>) {
        val steps = positions.zipWithNext { from, to -> to - from }
        assertTrue("$steps", steps.all { it > 0f } && steps.zipWithNext().all { (step, next) -> next < step })
    }
}
