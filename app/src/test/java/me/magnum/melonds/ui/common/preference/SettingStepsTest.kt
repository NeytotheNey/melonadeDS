package me.magnum.melonds.ui.common.preference

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class SettingStepsTest {

    @Test
    fun aStepStopsAtBothEnds() {
        assertEquals(1, steppedIndex(index = 0, direction = 1, count = 3))
        assertEquals(1, steppedIndex(index = 2, direction = -1, count = 3))
        assertNull(steppedIndex(index = 0, direction = -1, count = 3))
        assertNull(steppedIndex(index = 2, direction = 1, count = 3))
    }

    @Test
    fun withNothingPickedAnyStepPicksTheFirst() {
        assertEquals(0, steppedIndex(index = -1, direction = 1, count = 3))
        assertEquals(0, steppedIndex(index = -1, direction = -1, count = 3))
        assertNull(steppedIndex(index = -1, direction = 1, count = 0))
    }

    @Test
    fun aTouchPicksTheNearestStepAndTheEndsReachInwards() {
        assertEquals(0, sliderStepAt(x = 8f, width = 116, reach = 8f, steps = 10))
        assertEquals(5, sliderStepAt(x = 58f, width = 116, reach = 8f, steps = 10))
        assertEquals(10, sliderStepAt(x = 108f, width = 116, reach = 8f, steps = 10))
        assertEquals(0, sliderStepAt(x = -50f, width = 116, reach = 8f, steps = 10))
        assertEquals(10, sliderStepAt(x = 500f, width = 116, reach = 8f, steps = 10))
        // Before the bar has a width
        assertEquals(0, sliderStepAt(x = 0f, width = 0, reach = 8f, steps = 10))
    }
}
