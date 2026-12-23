package me.magnum.melonds.ui.romlist

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class DisplayMovesTest {

    @Test
    fun aWindowThatStaysOnItsDisplayWasNeverMoved() {
        val moves = DisplayMoves(firstDisplay = 0)

        assertFalse(moves.moveTo(0))
        assertFalse(moves.wasMoved)
    }

    @Test
    fun everyMoveCountsAlsoTheOneBackAndOneToAThirdDisplay() {
        val moves = DisplayMoves(firstDisplay = 0)

        assertTrue(moves.moveTo(2))
        assertFalse(moves.moveTo(2))
        assertTrue(moves.moveTo(0))
        assertTrue(moves.wasMoved)
        assertTrue(moves.moveTo(3))
    }
}
