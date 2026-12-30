package me.magnum.melonds.ui.romlist.ui

import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpRect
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

    private fun plan(width: Float, name: Float, margin: Float, fontScale: Float = 1f, count: String = "15", isWide: Boolean = false, steps: Boolean = false): ControlPlan {
        return planControls(width.dp, name.dp, margin.dp, labels(fontScale, count), fillsRoom = !isWide, wantsSteps = steps)
    }

    @Test
    fun theDesignsHaveTheirOwnSizes() {
        assertEquals(LibrarySizes(isWide = true, hasLowSide = false, side = 380.dp, strip = 102.dp, info = 0.dp, play = 172.dp, margin = 20.dp), librarySizes(1280.dp, 720.dp))
        val portrait = librarySizes(412.dp, 915.dp)
        assertFalse(portrait.isWide)
        assertEquals(74.dp, portrait.strip)
        assertEquals(235f, portrait.info.value, 1f)
        assertEquals(112f, portrait.play.value, 1f)
    }

    @Test
    fun aNarrowPanelInAHighWindowHasALowerPlay() {
        // Unfolded, without the system's bars
        val unfolded = librarySizes(852.dp, 808.dp)
        assertEquals(126.5f, unfolded.play.value, 0.1f)
        assertFalse(unfolded.hasLowSide)
    }

    @Test
    fun onAPhoneHeldSidewaysTheHeightLimitsPlay() {
        listOf(970 to 419, 915 to 388, 1140 to 497).forEach { (width, height) ->
            val sizes = librarySizes(width.dp, height.dp)
            assertEquals(height * 0.239f, sizes.play.value, 0.1f)
            assertTrue(sizes.hasLowSide)
        }
        assertEquals(80.dp, librarySizes(640.dp, 320.dp).play)
    }

    @Test
    fun aSmallSquareWindowPutsTheDetailsBelow() {
        assertFalse(librarySizes(427.dp, 320.dp).isWide)
        assertFalse(librarySizes(768.dp, 884.dp).isWide)
        assertTrue(librarySizes(640.dp, 480.dp).isWide)
    }

    @Test
    fun inTheWideDesignTheControlsAreAsWideAsTheTabsNeed() {
        val plan = plan(width = 880f, name = 195f, margin = 20f, isWide = true)

        assertEquals(195.dp, plan.name)
        assertTrue(plan.counts)
        assertEquals(249f, plan.row.value, 1f)
    }

    @Test
    fun aVeryLowWindowHasNoName() {
        listOf(40f, 0f, -20f).forEach { assertEquals(0.dp, plan(width = 880f, name = it, margin = 20f, isWide = true).name) }
    }

    @Test
    fun theStepsOnlyShowWhereTheyFitAndWidenTheControls() {
        val plan = plan(width = 880f, name = 195f, margin = 20f, isWide = true, steps = true)
        assertTrue(plan.steps)
        assertEquals(349f, plan.row.value, 1f)
        assertFalse(plan(width = 400f, name = 140f, margin = 12f, steps = true).steps)
    }

    @Test
    fun aNarrowWideWindowGivesTheControlsAllItsRoom() {
        val plan = plan(width = 360f, name = 90f, margin = 20f, count = "500", isWide = true)

        assertEquals(90.dp, plan.name)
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

        val plan = plan(width = narrowest.value + 20f, name = 0f, margin = 20f, fontScale = 0.5f, count = "5", isWide = true, steps = true)
        assertTrue(plan.steps)
        assertEquals(narrowest, plan.row)
        assertEquals(194.dp, ControlLabels(tab = 5.dp, countedTab = 5.dp, close = 44.dp).row(padding = 8.dp, counts = true, steps = true))
    }

    @Test
    fun aWindowSmallerThanItsMarginsLeavesNoRoomInsteadOfLessThanNone() {
        listOf(true, false).forEach { assertEquals(0.dp, plan(width = -8f, name = 0f, margin = 20f, isWide = it, steps = true).row) }
    }

    @Test
    fun theTallDesignKeepsItsName() {
        val plan = plan(width = 400f, name = 140f, margin = 12f)

        assertEquals(140.dp, plan.name)
        assertEquals(260.dp, plan.row)
        assertTrue(plan.counts)
    }

    @Test
    fun onANarrowPhoneWithLargeTextTheNameMakesRoomForTheControls() {
        val plan = plan(width = 348f, name = 122f, margin = 12f, fontScale = 1.3f, count = "500")

        assertTrue(plan.name > 56.dp)
        assertTrue(plan.counts)
        assertTrue(348.dp - plan.name >= labels(1.3f, "500").row(padding = 8.dp, counts = true, steps = false))
    }

    @Test
    fun theNameGoesFirstAndThenTheCounts() {
        val withoutName = plan(width = 320f, name = 110f, margin = 12f, fontScale = 1.3f, count = "500")
        assertEquals(0.dp, withoutName.name)
        assertTrue(withoutName.counts)

        val withoutCounts = plan(width = 270f, name = 90f, margin = 12f, fontScale = 1.3f, count = "500")
        assertEquals(0.dp, withoutCounts.name)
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

    @Test
    fun theNamesLettersAreAsLargeAsInTheDesigns() {
        // The cover screen held sideways
        assertEquals(83.5f + 18f, nameWidth(isWide = true, width = 639.dp, height = 321.dp).value, 0.5f)
        assertEquals(109f + 18f, nameWidth(isWide = false, width = 412.dp, height = 560.dp).value, 1f)
    }

    private fun oneRow(room: Float, fontScale: Float = 1f, count: String = "15", isSearching: Boolean = false, steps: Boolean = false, name: Float = 101f, leastRoom: Float = room): ControlPlan? {
        return planOneRow(room.dp, leastRoom.dp, name.dp, labels(fontScale, count), isSearching, wantsSteps = steps)
    }

    /** What the tabs leave of the row for the search field. */
    private fun ControlPlan.field(fontScale: Float = 1f): Float = (row - tabs - 16.dp - 6.dp - labels(fontScale, "15").close).value

    @Test
    fun aViewWithMoreRoomKeepsTheRowsOfTheOneWithTheLeast() {
        assertNull(oneRow(room = 600f, leastRoom = 300f))
        assertEquals(oneRow(room = 600f), oneRow(room = 600f, leastRoom = 500f))
    }

    @Test
    fun onACoverScreenHeldSidewaysTheRowLiesOverTheNameAndHasRoomForTheSteps() {
        val plan = oneRow(room = 641f)!!
        assertTrue(plan.isOneRow)
        assertEquals(101.dp, plan.name)
        assertEquals(641.dp, plan.row)
        assertEquals(249f, plan.tabs.value, 1f)
        assertTrue(plan.counts)

        val withSteps = oneRow(room = 641f, steps = true)!!
        assertTrue(withSteps.steps)
        assertEquals(349f, withSteps.tabs.value, 1f)
    }

    @Test
    fun anUnfoldedPhoneHasRoomForOneRowBesideTheDetails() {
        listOf(852 to 808, 943 to 656).forEach { (width, height) ->
            val sizes = librarySizes(width.dp, height.dp)
            val plan = oneRow(room = (width.dp - sizes.side - sizes.margin * 2).value, steps = true)!!
            assertTrue(plan.counts)
            assertTrue(plan.steps)
        }
    }

    @Test
    fun inOneRowTheCountsGoFirstAndThenTheRow() {
        assertTrue(oneRow(room = 430f)!!.counts)
        val withoutCounts = oneRow(room = 368f)!!
        assertFalse(withoutCounts.counts)
        assertEquals(101.dp, withoutCounts.name)
        assertNull(oneRow(room = 350f))
        assertFalse(oneRow(room = 500f, steps = true)!!.steps)
        assertEquals(0.dp, oneRow(room = 641f, name = 40f)!!.name)
    }

    @Test
    fun oneRowNeverTakesMoreThanItsRoom() {
        for (room in 0..900 step 5) for (fontScale in listOf(0.85f, 1f, 1.3f, 2f)) for (count in listOf("5", "500")) for (isSearching in listOf(true, false)) for (steps in listOf(true, false)) {
            val plan = oneRow(room.toFloat(), fontScale, count, isSearching, steps) ?: continue
            val labels = labels(fontScale, count)
            val end = if (isSearching) 120.dp + 6.dp + labels.close else BUTTONS_WIDTH
            val case = "$room, $fontScale, $count, $isSearching, $steps"
            assertTrue(case, (plan.tabs + ONE_ROW_GAP + end - plan.row).value <= 0.01f)
            assertTrue(case, plan.tabs >= labels.tabsOfOneRow(padding = 8.dp, plan.counts, plan.steps))
        }
    }

    @Test
    fun theSearchKeepsTheNumberOfRows() {
        for (room in 300..900 step 5) for (fontScale in listOf(1f, 1.3f, 2f)) {
            assertEquals(oneRow(room.toFloat(), fontScale) == null, oneRow(room.toFloat(), fontScale, isSearching = true) == null)
        }
    }

    @Test
    fun theCountsMakeRoomForTheSearchField() {
        val roomy = oneRow(room = 600f, isSearching = true)!!
        assertTrue(roomy.counts)
        assertTrue(roomy.field() >= 199.9f)

        assertTrue(oneRow(room = 480f)!!.counts)
        val tight = oneRow(room = 480f, isSearching = true)!!
        assertFalse(tight.counts)
        assertTrue(tight.field() >= 199.9f)
    }

    /** The row's start on a cover screen held sideways, with a camera in the 43 dp at the start and a navigation bar of [bar]. */
    private fun rowStart(vararg cutouts: DpRect, bar: Dp = 0.dp): Dp {
        return oneRowStart(barStart = bar, insetStart = maxOf(bar, 43.dp), margin = 20.dp, end = 661.dp, top = 12.dp, cutouts.toList())
    }

    @Test
    fun onlyACutoutBesideTheRowPushesItIn() {
        assertEquals(20.dp, rowStart())
        assertEquals(20.dp, rowStart(DpRect(0.dp, 200.dp, 43.dp, 243.dp)))
        assertEquals(63.dp, rowStart(DpRect(0.dp, 10.dp, 43.dp, 50.dp)))
        // One that ends where the row begins, and one at the other side of the window
        assertEquals(20.dp, rowStart(DpRect(0.dp, 56.dp, 43.dp, 90.dp)))
        assertEquals(20.dp, rowStart(DpRect(927.dp, 10.dp, 970.dp, 50.dp)))
    }

    @Test
    fun aCutoutKnownOnlyByItsInsetPushesTheRowIn() {
        val besideTheRow = listOf(DpRect(0.dp, 200.dp, 43.dp, 243.dp))
        assertEquals(besideTheRow, trustedCutouts(besideTheRow, boundsInset = 43.dp, inset = 43.dp, height = 443.dp))
        assertEquals(emptyList<DpRect>(), trustedCutouts(emptyList(), boundsInset = 0.dp, inset = 0.dp, height = 443.dp))

        // Bounds of another display, or none
        val others = trustedCutouts(besideTheRow, boundsInset = 30.dp, inset = 43.dp, height = 443.dp)
        assertEquals(63.dp, rowStart(*others.toTypedArray()))
        assertEquals(63.dp, rowStart(*trustedCutouts(emptyList(), boundsInset = 0.dp, inset = 43.dp, height = 443.dp).toTypedArray()))
        // The display that the window moved to has no cutout
        val none = trustedCutouts(listOf(DpRect(0.dp, 10.dp, 43.dp, 50.dp)), boundsInset = 43.dp, inset = 0.dp, height = 443.dp)
        assertEquals(20.dp, rowStart(*none.toTypedArray()))
    }

    @Test
    fun aNavigationBarAlwaysPushesTheRowIn() {
        assertEquals(68.dp, rowStart(bar = 48.dp))
        assertEquals(68.dp, rowStart(DpRect(0.dp, 200.dp, 43.dp, 243.dp), bar = 48.dp))
    }
}
