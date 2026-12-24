package me.magnum.melonds.ui.romlist.ui

import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.coerceAtLeast
import androidx.compose.ui.unit.dp
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LibraryLayoutTest {

    /** JetBrains Mono at 13dp: 0.6 em a letter and 0.06 em after it. */
    private fun labels(fontScale: Float, count: String): ControlLabels {
        fun width(text: String): Dp = (text.length * 13 * 0.66f * fontScale).dp
        return ControlLabels(tab = width("ALL"), countedTab = width("ALL") + 8.dp + width(count), close = (width("CLOSE") + 20.dp).coerceAtLeast(44.dp))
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
        assertEquals(194.dp, ControlLabels(tab = 5.dp, countedTab = 5.dp, close = 44.dp).row(padding = 8.dp, counts = true, steps = true))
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

    @Test
    fun onlyAPhoneHeldSidewaysIsLow() {
        listOf(970 to 443, 915 to 412, 640 to 360, 1140 to 521).forEach { (width, height) -> assertTrue("$width x $height", isLowWindow(width.dp, height.dp)) }
        listOf(443 to 970, 884 to 768, 768 to 884, 1280 to 720, 960 to 600, 427 to 320).forEach { (width, height) -> assertFalse("$width x $height", isLowWindow(width.dp, height.dp)) }
    }

    @Test
    fun aLowWindowIsLaidOutTheSameWithAndWithoutTheStatusBar() {
        listOf(970 to 443, 480 to 479, 1000 to 559).forEach { (width, height) ->
            assertTrue(isLowWindow(width.dp, height.dp))
            listOf(0, 24, 48).forEach { bar ->
                val sizes = librarySizes(width.dp, (height - bar).dp)
                assertTrue(sizes.isWide)
                assertEquals(64.dp, sizes.strip)
            }
        }
    }

    private fun oneRow(width: Float, word: Float, fontScale: Float = 1f, count: String = "15", isSearching: Boolean = false, steps: Boolean = false): ControlPlan? {
        return planOneRow(width.dp, word.dp, margin = 20.dp, labels(fontScale, count), isSearching, wantsSteps = steps)
    }

    /** What the tabs leave of the row for the search field. */
    private fun ControlPlan.field(fontScale: Float = 1f): Float = (row - tabs - 16.dp - 6.dp - labels(fontScale, "15").close).value

    @Test
    fun onACoverScreenHeldSidewaysTheTabsAndButtonsShareARowBesideTheWord() {
        val plan = oneRow(width = 619f, word = 107f)!!

        assertTrue(plan.isOneRow)
        assertEquals(107.dp, plan.word)
        assertEquals(512.dp, plan.row)
        assertEquals(249f, plan.tabs.value, 1f)
        assertTrue(plan.counts)
    }

    @Test
    fun inOneRowTheWordGoesFirstThenTheCountsAndThenTheRow() {
        val narrowWord = oneRow(width = 510f, word = 107f)!!
        assertTrue(narrowWord.word in 48.dp..106.dp)
        assertTrue(narrowWord.counts)

        val withoutWord = oneRow(width = 450f, word = 107f)!!
        assertEquals(0.dp, withoutWord.word)
        assertTrue(withoutWord.counts)

        val withoutCounts = oneRow(width = 388f, word = 79f)!!
        assertEquals(0.dp, withoutCounts.word)
        assertFalse(withoutCounts.counts)

        assertNull(oneRow(width = 370f, word = 79f))
    }

    @Test
    fun oneRowNeverTakesMoreThanItsRoom() {
        for (width in 0..900 step 5) for (fontScale in listOf(0.85f, 1f, 1.3f, 2f)) for (count in listOf("5", "500")) for (isSearching in listOf(true, false)) for (steps in listOf(true, false)) {
            val plan = oneRow(width.toFloat(), word = 107f, fontScale, count, isSearching, steps) ?: continue
            val labels = labels(fontScale, count)
            val end = if (isSearching) 120.dp + 6.dp + labels.close else BUTTONS_WIDTH
            val case = "$width, $fontScale, $count, $isSearching, $steps"
            assertTrue(case, (plan.tabs + ONE_ROW_GAP + end - plan.row).value <= 0.01f)
            assertTrue(case, plan.tabs >= labels.tabsOfOneRow(padding = 8.dp, plan.counts, plan.steps))
            assertTrue(case, (maxOf(plan.word, 20.dp) + plan.row - width.dp).value <= 0.01f)
        }
    }

    @Test
    fun theSearchKeepsTheNumberOfRowsAndTheWord() {
        for (width in 300..900 step 5) for (fontScale in listOf(1f, 1.3f, 2f)) {
            val plan = oneRow(width.toFloat(), word = 107f, fontScale)
            assertEquals(plan?.word, oneRow(width.toFloat(), word = 107f, fontScale, isSearching = true)?.word)
        }
    }

    @Test
    fun theCountsMakeRoomForTheSearchField() {
        val roomy = oneRow(width = 700f, word = 107f, isSearching = true)!!
        assertTrue(roomy.counts)
        assertTrue(roomy.field() >= 199.9f)

        assertTrue(oneRow(width = 580f, word = 107f)!!.counts)
        val tight = oneRow(width = 580f, word = 107f, isSearching = true)!!
        assertFalse(tight.counts)
        assertTrue(tight.field() >= 199.9f)
    }

    @Test
    fun inOneRowTheStepsOnlyShowWhereTheyFit() {
        assertFalse(oneRow(width = 619f, word = 107f, steps = true)!!.steps)
        val roomy = oneRow(width = 800f, word = 107f, steps = true)!!
        assertTrue(roomy.steps)
        assertEquals(349f, roomy.tabs.value, 1f)
    }
}
