package me.magnum.melonds.ui.romlist.ui

import org.junit.Assert.assertEquals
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
