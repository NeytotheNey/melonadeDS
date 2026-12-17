package me.magnum.melonds.ui.romlist.ui

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class WholeInContentTest {

    @Test
    fun anItemThatFitsBetweenTheEdgesIsWhole() {
        assertTrue(isWholeInContent(offset = 0, size = 50, contentEnd = 300))
        assertTrue(isWholeInContent(offset = 250, size = 50, contentEnd = 300))
    }

    @Test
    fun anItemCutAtEitherEdgeIsNot() {
        assertFalse(isWholeInContent(offset = -1, size = 50, contentEnd = 300))
        assertFalse(isWholeInContent(offset = 251, size = 50, contentEnd = 300))
    }
}
