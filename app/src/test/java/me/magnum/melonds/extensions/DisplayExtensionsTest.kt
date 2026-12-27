package me.magnum.melonds.extensions

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class DisplayExtensionsTest {

    @Test
    fun aGbaSessionAsksForTheFastestMultipleOf60() {
        assertEquals(120f, pickedRate(60f, 120f))
        assertEquals(120f, pickedRate(120f, 60f))
        assertEquals(60f, pickedRate(60f))
        assertEquals(119.88f, pickedRate(59.94f, 119.88f))
        // Otherwise the panels could still switch between 120 and 240
        assertEquals(240f, pickedRate(60f, 120f, 240f))
    }

    @Test
    fun aRateThatIsNoMultipleOf60IsNotPicked() {
        assertEquals(60f, pickedRate(60f, 90f))
        assertEquals(60f, pickedRate(60f, 144f))
        assertEquals(120f, pickedRate(60f, 90f, 120f, 144f))
        assertNull(pickedRate(90f))
        assertNull(pickedRate(24f, 48f))
    }

    @Test
    fun aModeOfAnotherResolutionIsNotPicked() {
        val current = DisplayMode(id = 1, width = 1080, height = 1920, refreshRate = 60f)
        val fast = DisplayMode(id = 2, width = 1080, height = 1920, refreshRate = 120f)
        val smaller = DisplayMode(id = 3, width = 720, height = 1280, refreshRate = 240f)
        val otherHeight = DisplayMode(id = 4, width = 1080, height = 2400, refreshRate = 240f)
        assertEquals(fast, findGbaPanelMode(listOf(smaller, current, otherHeight, fast), current))
        assertEquals(current, findGbaPanelMode(listOf(smaller, current, otherHeight), current))
    }

    private fun pickedRate(vararg rates: Float): Float? {
        val modes = rates.mapIndexed { index, rate -> DisplayMode(id = index + 1, width = 1080, height = 1920, refreshRate = rate) }
        return findGbaPanelMode(modes, modes.first())?.refreshRate
    }
}
