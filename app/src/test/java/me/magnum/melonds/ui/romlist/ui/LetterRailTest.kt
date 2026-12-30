package me.magnum.melonds.ui.romlist.ui

import androidx.compose.ui.unit.dp
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class LetterRailTest {

    @Test
    fun theLettersShareTheRoomButStayTogetherWhereThereIsMore() {
        assertEquals(10.dp, letterStep(count = 27, length = 270.dp))
        assertEquals(16.dp, letterStep(count = 5, length = 400.dp))
    }

    @Test
    fun thereIsNoRailWhereNotAllLettersFit() {
        assertEquals(9.dp, letterStep(count = 27, length = 243.dp))
        assertNull(letterStep(count = 27, length = 242.dp))
        assertNull(letterStep(count = 2, length = 0.dp))
    }

    @Test
    fun oneLetterTellsNothingApart() {
        assertNull(letterStep(count = 1, length = 400.dp))
        assertNull(letterStep(count = 0, length = 400.dp))
    }
}
