package me.magnum.melonds.ui.romlist.ui

import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LibraryLayoutTest {

    /** JetBrains Mono at 13dp: 0.6 em a letter and 0.06 em after it. */
    private fun labels(fontScale: Float, count: String): ControlLabels {
        fun width(text: String): Dp = (text.length * 13 * 0.66f * fontScale).dp
        return ControlLabels(tab = width("ALL"), countedTab = width("ALL") + 8.dp + width(count))
    }

    private fun plan(width: Float, word: Float, margin: Float, fontScale: Float = 1f, count: String = "15", isWide: Boolean = false, steps: Boolean = false): ControlPlan {
        return planControls(width.dp, word.dp, margin.dp, labels(fontScale, count), fillsRoom = !isWide, wantsSteps = steps)
    }

    @Test
    fun theDesignsHaveTheirOwnSizes() {
        assertEquals(LibrarySizes(isWide = true, side = 380.dp, strip = 102.dp, info = 0.dp, play = 172.dp, margin = 20.dp), librarySizes(1280.dp, 720.dp))
        val portrait = librarySizes(412.dp, 915.dp)
        assertFalse(portrait.isWide)
        assertEquals(74.dp, portrait.strip)
        assertEquals(235f, portrait.info.value, 1f)
        assertEquals(112f, portrait.play.value, 1f)
    }

    @Test
    fun aSmallSquareWindowPutsTheDetailsBelow() {
        assertFalse(librarySizes(427.dp, 320.dp).isWide)
        assertFalse(librarySizes(768.dp, 884.dp).isWide)
        assertTrue(librarySizes(640.dp, 480.dp).isWide)
    }

    @Test
    fun inTheWideDesignTheControlsAreAsWideAsTheTabsNeed() {
        val plan = plan(width = 880f, word = 195f, margin = 20f, isWide = true)

        assertEquals(195.dp, plan.word)
        assertTrue(plan.counts)
        assertEquals(249f, plan.row.value, 1f)
    }

    @Test
    fun aLowWindowHasNoWord() {
        listOf(40f, 0f, -20f).forEach { assertEquals(0.dp, plan(width = 880f, word = it, margin = 20f, isWide = true).word) }
    }

    @Test
    fun theStepsOnlyShowWhereTheyFitAndWidenTheControls() {
        val plan = plan(width = 880f, word = 195f, margin = 20f, isWide = true, steps = true)
        assertTrue(plan.steps)
        assertEquals(349f, plan.row.value, 1f)
        assertFalse(plan(width = 400f, word = 140f, margin = 12f, steps = true).steps)
    }

    @Test
    fun aNarrowWideWindowGivesTheControlsAllItsRoom() {
        val plan = plan(width = 360f, word = 90f, margin = 20f, count = "500", isWide = true)

        assertEquals(90.dp, plan.word)
        assertEquals(270.dp, plan.row)
    }

    @Test
    fun withShortTabsTheFourButtonsCanStillBeTouched() {
        assertEquals(194.dp, labels(fontScale = 0.5f, count = "5").row(padding = 8.dp, counts = false, steps = false))
    }

    @Test
    fun theStepsTakeUpWhatShortTabsLeaveOfTheRow() {
        val narrowest = labels(fontScale = 0.5f, count = "5").row(padding = 8.dp, counts = true, steps = true)
        assertTrue(narrowest < 194.dp + 100.dp)

        val plan = plan(width = narrowest.value + 20f, word = 0f, margin = 20f, fontScale = 0.5f, count = "5", isWide = true, steps = true)
        assertTrue(plan.steps)
        assertEquals(narrowest, plan.row)
        assertEquals(194.dp, ControlLabels(tab = 5.dp, countedTab = 5.dp).row(padding = 8.dp, counts = true, steps = true))
    }

    @Test
    fun aWindowSmallerThanItsMarginsLeavesNoRoomInsteadOfLessThanNone() {
        listOf(true, false).forEach { assertEquals(0.dp, plan(width = -8f, word = 0f, margin = 20f, isWide = it, steps = true).row) }
    }

    @Test
    fun theTallDesignKeepsItsWord() {
        val plan = plan(width = 400f, word = 140f, margin = 12f)

        assertEquals(140.dp, plan.word)
        assertEquals(260.dp, plan.row)
        assertTrue(plan.counts)
    }

    @Test
    fun onANarrowPhoneWithLargeTextTheWordMakesRoomForTheControls() {
        val plan = plan(width = 348f, word = 122f, margin = 12f, fontScale = 1.3f, count = "500")

        assertTrue(plan.word > 48.dp)
        assertTrue(plan.counts)
        assertTrue(348.dp - plan.word >= labels(1.3f, "500").row(padding = 8.dp, counts = true, steps = false))
    }

    @Test
    fun theWordGoesFirstAndThenTheCounts() {
        val withoutWord = plan(width = 320f, word = 110f, margin = 12f, fontScale = 1.3f, count = "500")
        assertEquals(0.dp, withoutWord.word)
        assertTrue(withoutWord.counts)

        val withoutCounts = plan(width = 270f, word = 90f, margin = 12f, fontScale = 1.3f, count = "500")
        assertEquals(0.dp, withoutCounts.word)
        assertFalse(withoutCounts.counts)
    }
}
