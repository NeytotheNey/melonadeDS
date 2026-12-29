package me.magnum.melonds.ui.romlist.ui

import androidx.compose.ui.unit.dp
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class GameGridTest {

    @Test
    fun theColumnsFollowTheWidth() {
        // The lower screen of a Pocket Duo, a phone, and a window that is tiny for a moment
        assertEquals(5, gridColumns(600.dp, gap = 20.dp))
        assertEquals(3, gridColumns(388.dp, gap = 12.dp))
        assertEquals(1, gridColumns(30.dp, gap = 12.dp))
    }

    @Test
    fun leftAndRightStopAtTheRowsEnds() {
        assertEquals(6, placeInRow(5, step = 1, count = 12, columns = 5))
        assertEquals(5, placeInRow(6, step = -1, count = 12, columns = 5))
        assertNull(placeInRow(4, step = 1, count = 12, columns = 5))
        assertNull(placeInRow(5, step = -1, count = 12, columns = 5))
        assertNull(placeInRow(0, step = -1, count = 12, columns = 5))
        // The end of a short last row
        assertNull(placeInRow(11, step = 1, count = 12, columns = 5))
    }

    @Test
    fun upAndDownStayInTheColumn() {
        assertEquals(8, placeInColumn(3, step = 1, count = 12, columns = 5))
        assertEquals(3, placeInColumn(8, step = -1, count = 12, columns = 5))
        assertNull(placeInColumn(3, step = -1, count = 12, columns = 5))
        assertNull(placeInColumn(11, step = 1, count = 12, columns = 5))
    }

    @Test
    fun downToAShortLastRowGoesToTheLastGame() {
        assertEquals(11, placeInColumn(6, step = 1, count = 12, columns = 5))
        assertEquals(11, placeInColumn(9, step = 1, count = 12, columns = 5))
        // A full last row ends where the count does
        assertNull(placeInColumn(9, step = 1, count = 10, columns = 5))
    }
}
