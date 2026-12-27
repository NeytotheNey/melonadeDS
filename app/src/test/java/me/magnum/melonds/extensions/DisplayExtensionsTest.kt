package me.magnum.melonds.extensions

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class DisplayExtensionsTest {

    @Test
    fun aGbaSessionAsksForTheFastestMultipleOf60() {
        assertEquals(120f, rateOnEqualPanels(60f, 120f))
        assertEquals(120f, rateOnEqualPanels(120f, 60f))
        assertEquals(60f, rateOnEqualPanels(60f))
        assertEquals(119.88f, rateOnEqualPanels(59.94f, 119.88f))
        // Otherwise the panels could still switch between 120 and 240
        assertEquals(240f, rateOnEqualPanels(60f, 120f, 240f))
    }

    @Test
    fun aRateThatIsNoMultipleOf60IsNotPicked() {
        assertEquals(60f, rateOnEqualPanels(60f, 90f))
        assertEquals(60f, rateOnEqualPanels(60f, 144f))
        assertEquals(120f, rateOnEqualPanels(60f, 90f, 120f, 144f))
        assertNull(rateOnEqualPanels(90f))
        assertNull(rateOnEqualPanels(24f, 48f))
    }

    @Test
    fun bothWindowsAskForARateThatBothPanelsHave() {
        val fastPanel = panel(60f, 120f)
        val slowPanel = panel(60f)
        assertEquals(60f, findGbaPanelMode(fastPanel, slowPanel)?.refreshRate)
        assertEquals(60f, findGbaPanelMode(slowPanel, fastPanel)?.refreshRate)
        assertEquals(120f, findGbaPanelMode(panel(60f, 120f, 240f), fastPanel)?.refreshRate)
        assertEquals(120f, findGbaPanelMode(fastPanel, panel(60f, 120f, 240f))?.refreshRate)
    }

    @Test
    fun ratesOfTwoPanelsMayDifferALittle() {
        assertEquals(120.00001f, findGbaPanelMode(panel(60f, 120.00001f), panel(59.94f, 119.88f))?.refreshRate)
        assertEquals(119.88f, findGbaPanelMode(panel(59.94f, 119.88f), panel(60f, 120.00001f))?.refreshRate)
    }

    @Test
    fun withoutASharedRateAWindowAsksFor60OrNothing() {
        assertEquals(60f, findGbaPanelMode(panel(60f, 120f), other = null)?.refreshRate)
        assertEquals(60f, findGbaPanelMode(panel(60f, 120f), panel(90f))?.refreshRate)
        assertEquals(60f, findGbaPanelMode(panel(60f), panel(120f))?.refreshRate)
        assertNull(findGbaPanelMode(panel(120f), panel(60f)))
        assertNull(findGbaPanelMode(panel(120f), other = null))
    }

    @Test
    fun aModeOfAnotherResolutionIsNotPicked() {
        val current = DisplayMode(id = 1, width = 1080, height = 1920, refreshRate = 60f)
        val fast = DisplayMode(id = 2, width = 1080, height = 1920, refreshRate = 120f)
        val smaller = DisplayMode(id = 3, width = 720, height = 1280, refreshRate = 120f)
        val otherHeight = DisplayMode(id = 4, width = 1080, height = 2400, refreshRate = 120f)
        val withFast = PanelModes(listOf(smaller, current, otherHeight, fast), current)
        val withoutFast = PanelModes(listOf(smaller, current, otherHeight), current)
        assertEquals(fast, findGbaPanelMode(withFast, withFast))
        assertEquals(current, findGbaPanelMode(withoutFast, withFast))
        assertEquals(current, findGbaPanelMode(withFast, withoutFast))
    }

    @Test
    fun theModeIsTheWindowsOwnOnPanelsOfDifferentSizes() {
        val top = PanelModes(listOf(DisplayMode(1, 1080, 1920, 60f), DisplayMode(2, 1080, 1920, 120f)), DisplayMode(1, 1080, 1920, 60f))
        val bottom = PanelModes(listOf(DisplayMode(7, 1080, 1240, 120f), DisplayMode(8, 1080, 1240, 60f)), DisplayMode(8, 1080, 1240, 60f))
        assertEquals(2, findGbaPanelMode(top, bottom)?.id)
        assertEquals(7, findGbaPanelMode(bottom, top)?.id)
    }

    private fun rateOnEqualPanels(vararg rates: Float) = findGbaPanelMode(panel(*rates), panel(*rates))?.refreshRate

    private fun panel(vararg rates: Float): PanelModes {
        val modes = rates.mapIndexed { index, rate -> DisplayMode(id = index + 1, width = 1080, height = 1920, refreshRate = rate) }
        return PanelModes(modes, modes.first())
    }
}
