package me.magnum.melonds.ui.romlist

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class DisplayMovesTest {

    @Test
    fun aWindowThatStaysOnItsDisplayWasNeverMoved() {
        val moves = DisplayMoves(firstDisplay = 0)

        moves.update(0)

        assertFalse(moves.wasMoved)
    }

    @Test
    fun aMovedWindowStaysMovedAlsoAfterAMoveBack() {
        val moves = DisplayMoves(firstDisplay = 0)

        moves.update(2)
        assertTrue(moves.wasMoved)
        moves.update(0)
        assertTrue(moves.wasMoved)
    }
}
