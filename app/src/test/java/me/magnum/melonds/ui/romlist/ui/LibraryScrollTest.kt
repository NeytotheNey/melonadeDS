package me.magnum.melonds.ui.romlist.ui

import androidx.compose.runtime.mutableStateOf
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import me.magnum.melonds.ui.common.PaddedListBringIntoViewSpec
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LibraryScrollTest {

    @Test
    fun anItemThatFitsBetweenTheEdgesStaysWhereItIs() {
        assertEquals(0, distanceToWhole(offset = 0, size = 50, contentEnd = 300, margin = 0))
        assertEquals(0, distanceToWhole(offset = 250, size = 50, contentEnd = 300, margin = 0))
        assertEquals(0, distanceToWhole(offset = 50, size = 50, contentEnd = 150, margin = 50))
    }

    @Test
    fun anItemCutAtAnEdgeComesJustInside() {
        assertEquals(-20, distanceToWhole(offset = -20, size = 50, contentEnd = 300, margin = 0))
        assertEquals(10, distanceToWhole(offset = 260, size = 50, contentEnd = 300, margin = 0))
    }

    @Test
    fun theMarginKeepsTheNeighborsInSight() {
        assertEquals(-50, distanceToWhole(offset = 0, size = 50, contentEnd = 300, margin = 50))
        assertEquals(50, distanceToWhole(offset = 250, size = 50, contentEnd = 300, margin = 50))
    }

    @Test
    fun theNextRowInADirectionComesJustInside() {
        val spec = PaddedListBringIntoViewSpec(leadingPadding = 100f, trailingPadding = 60f)

        assertEquals(0f, spec.calculateScrollDistance(offset = 100f, size = 80f, containerSize = 400f), 0f)
        assertEquals(80f, spec.calculateScrollDistance(offset = 340f, size = 80f, containerSize = 400f), 0f)
        assertEquals(-80f, spec.calculateScrollDistance(offset = 20f, size = 80f, containerSize = 400f), 0f)
        // Also when a held direction is some rows ahead
        assertEquals(240f, spec.calculateScrollDistance(offset = 500f, size = 80f, containerSize = 400f), 0f)
        assertEquals(-240f, spec.calculateScrollDistance(offset = -140f, size = 80f, containerSize = 400f), 0f)
    }

    @Test
    fun aRowPartlyUnderTheControlsComesDownInAShortList() {
        val spec = PaddedListBringIntoViewSpec(leadingPadding = 150f, trailingPadding = 60f)
        assertEquals(-10f, spec.calculateScrollDistance(offset = 140f, size = 80f, containerSize = 400f), 0f)
    }

    @Test
    fun aQuarterOfTheFocusedRowIsInSightAtOnce() {
        // The animation has the time for what is left
        assertEquals(0, distanceToCatchUp(distance = 0, size = 80))
        assertEquals(0, distanceToCatchUp(distance = 60, size = 80))
        assertEquals(20, distanceToCatchUp(distance = 80, size = 80))
        assertEquals(-20, distanceToCatchUp(distance = -80, size = 80))
        // A held direction in slow frames
        assertEquals(100, distanceToCatchUp(distance = 160, size = 80))
    }

    @Test
    fun aScrollThatWasCutShortDoesNotCountAsDone() = runBlocking {
        val last = mutableStateOf("0 a")
        val scrolls = mutableListOf<String>()
        val cut = launch(start = CoroutineStart.UNDISPATCHED) { scrollToNewPlace("5 b", last) { awaitCancellation() } }
        cut.cancelAndJoin()

        scrollToNewPlace("0 a", last) { scrolls += "a" }
        scrollToNewPlace("0 a", last) { scrolls += "a again" }

        assertEquals(listOf("a"), scrolls)
    }

    @Test
    fun capitalsOfThePixelFontTakeWholeFontPixels() {
        val capital = 10 * 75f / 1400f
        assertEquals(WordFit(fontPx = 15 * 1400f / 75f, baseline = 150f, isPixelFont = true), fitWord(room = 158f, inkTop = capital, inkBottom = 0f))
    }

    @Test
    fun lettersOfAnotherFontFitWholeIntoTheColumn() {
        val fit = fitWord(room = 100f, inkTop = 0.9f, inkBottom = 0.1f)

        assertEquals(100f, fit.fontPx, 0.01f)
        assertEquals(90f, fit.baseline, 0.01f)
        assertFalse(fit.isPixelFont)
    }

    @Test
    fun tailsAndBracketsReachPastThePixelFontsCapitals() {
        val fontPixel = 75f / 1400f
        val fit = fitWord(room = 158f, inkTop = 10 * fontPixel, inkBottom = 0f)

        // A comma, two font pixels down, and a bracket, one up
        assertEquals(180f, fit.depth(2 * fontPixel), 0.01f)
        assertEquals(15f, fit.rise(11 * fontPixel), 0.01f)
        // A name without either
        assertEquals(150f, fit.depth(0f), 0.01f)
        assertEquals(0f, fit.rise(10 * fontPixel), 0.01f)
        assertEquals(150f, fit.depth(-fontPixel), 0.01f)
    }

    @Test
    fun onlyAnotherFontsBracketsKeepTheLettersOffTheLeftEdge() {
        val fontPixel = 75f / 1400f
        assertEquals(0f, fitWord(room = 158f, inkTop = 10 * fontPixel, inkBottom = 0f).leftShift(11 * fontPixel), 0.01f)

        val other = fitWord(room = 100f, inkTop = 0.8f, inkBottom = 0.2f)
        assertEquals(10f, other.leftShift(0.9f), 0.01f)
        assertEquals(0f, other.leftShift(0.8f), 0.01f)
    }

    @Test
    fun theNamesCopiesLeaveNoHoleWhileTheyMove() {
        for (height in listOf(1f, 321f, 900f, 2000f)) for (period in listOf(70f, 150f, 321f, 5000f)) {
            val copies = copiesFor(height, period)
            // The one that would come next, moved as far as they get, is still over the top edge
            assertTrue("$height, $period", height + period - copies * period <= 0f)
            assertTrue("$height, $period", height + period - (copies - 1) * period > 0f)
        }
    }

    @Test
    fun theNameMovesAtItsSpeedAndStartsOverAfterEachPeriod() {
        assertEquals(20f, movedOn(offset = 0f, nanos = 500_000_000, speed = 40f, period = 300f), 0.001f)
        assertEquals(10f, movedOn(offset = 290f, nanos = 500_000_000, speed = 40f, period = 300f), 0.001f)
        // After a long stop between two frames
        assertEquals(100f, movedOn(offset = 0f, nanos = 10_000_000_000, speed = 40f, period = 150f), 0.001f)
    }

    @Test
    fun aSecondOfFramesMovesTheNameAsFarAsOneStep() {
        var offset = 0f
        repeat(120) { offset = movedOn(offset, nanos = 1_000_000_000L / 120, speed = 40f, period = 300f) }
        assertEquals(40f, offset, 0.01f)
    }

    @Test
    fun theTitleLosesItsVersionFirstAndThenItsSuffix() {
        assertEquals(TitleParts(suffix = true, version = true), titleParts(room = 198, name = 100, suffix = 50, version = 40, gap = 8))
        assertEquals(TitleParts(suffix = true, version = false), titleParts(room = 197, name = 100, suffix = 50, version = 40, gap = 8))
        assertEquals(TitleParts(suffix = false, version = false), titleParts(room = 149, name = 100, suffix = 50, version = 40, gap = 8))
    }

    @Test
    fun aSwipeToTheLeftGoesOnAndOneToTheRightGoesBack() {
        assertEquals(1, swipeStep(distance = -60f, speed = 0f, minDistance = 48f, minSpeed = 500f))
        assertEquals(-1, swipeStep(distance = 60f, speed = 0f, minDistance = 48f, minSpeed = 500f))
        assertEquals(1, swipeStep(distance = -10f, speed = -900f, minDistance = 48f, minSpeed = 500f))
    }

    @Test
    fun aSmallSwipeOrOneFlungBackDoesNotGoOn() {
        assertEquals(0, swipeStep(distance = -20f, speed = -100f, minDistance = 48f, minSpeed = 500f))
        assertEquals(-1, swipeStep(distance = -60f, speed = 900f, minDistance = 48f, minSpeed = 500f))
    }

    @Test
    fun factsThatDoNotFitWholeAreLeftOut() {
        val heights = listOf(10, 20, 20, 30)
        assertEquals(4, fittingCount(heights, gap = 5, room = 95))
        assertEquals(3, fittingCount(heights, gap = 5, room = 94))
        assertEquals(0, fittingCount(heights, gap = 5, room = 9))
        assertEquals(0, fittingCount(emptyList(), gap = 5, room = 9))
    }
}
