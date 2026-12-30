package me.magnum.melonds.ui.romlist.ui

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LetterPopupTest {

    private val speed = ScrollSpeed(limit = 1000f)

    /** Moves by [step] px each 16 ms for [frames] frames from [start], and tells which of them were fast. */
    private fun scroll(step: Float, frames: Int, start: Long = 1000): List<Boolean> = List(frames) { speed.isFastAfter(step, start + it * 16L) }

    @Test
    fun aFastScrollIsFastInBothDirectionsAfterAMoment() {
        assertTrue(scroll(step = 30f, frames = 10).last())
        assertTrue(scroll(step = -30f, frames = 10, start = 5000).last())
        assertFalse(scroll(step = 30f, frames = 3, start = 9000).any { it })
    }

    @Test
    fun aSlowScrollIsNot() {
        assertFalse(scroll(step = 10f, frames = 60).any { it })
    }

    @Test
    fun aFastScrollStaysFastUntilItSlowsDown() {
        assertEquals(1, scroll(step = 30f, frames = 60).zipWithNext().count { (before, after) -> before != after })
        assertFalse(scroll(step = 5f, frames = 12, start = 1000 + 60 * 16L).last())
    }

    @Test
    fun aRestStartsTheMeasureOver() {
        scroll(step = 30f, frames = 10)
        // A single jump after it has no time to go by
        assertFalse(speed.isFastAfter(500f, 3000))
        assertFalse(speed.isFastAfter(1f, 3016))
    }
}
