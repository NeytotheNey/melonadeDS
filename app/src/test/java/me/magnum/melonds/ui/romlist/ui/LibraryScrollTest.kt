package me.magnum.melonds.ui.romlist.ui

import androidx.compose.runtime.mutableStateOf
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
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
    fun aWordInAnotherFontEndsAfterAWholeCharacter() {
        val widthOf = { characters: Int -> characters * 50f }
        assertEquals(2, wholeCharacters(count = 3, room = 149f, widthOf))
        assertEquals(3, wholeCharacters(count = 3, room = 150f, widthOf))
        assertEquals(1, wholeCharacters(count = 3, room = 20f, widthOf))
    }

    @Test
    fun aRightToLeftWordKeepsItsFirstCharactersToo() {
        // Where each character ends, counted from the left, in a word 180 px wide that starts at its right edge
        val ends = listOf(140f, 90f, 60f, 0f)
        assertEquals(2, wholeCharacters(ends.size, room = 100f) { 180f - ends[it - 1] })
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
