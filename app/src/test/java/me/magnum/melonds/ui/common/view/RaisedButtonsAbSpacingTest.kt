package me.magnum.melonds.ui.common.view

import org.junit.Assert.assertEquals
import org.junit.Test

class RaisedButtonsAbSpacingTest {

    @Test
    fun noSpacingKeepsTheFixedPlacement() {
        assertEquals(512f, RaisedButtons.spacedDesignSize(0f))
        assertEquals(352f, RaisedButtons.abACenterX(0f))
        assertEquals(320f, RaisedButtons.abBCenterY(0f))
    }

    @Test
    fun fullSpacingKeepsEachButtonAtItsCornerInTheLargerBox() {
        val size = RaisedButtons.spacedDesignSize(1f)
        assertEquals(768f, size)
        assertEquals(608f, RaisedButtons.abACenterX(1f))
        assertEquals(576f, RaisedButtons.abBCenterY(1f))
        // Same distance to A's right edge and B's bottom edge as at spacing 0
        assertEquals(512f - 352f, size - RaisedButtons.abACenterX(1f))
        assertEquals(512f - 320f, size - RaisedButtons.abBCenterY(1f))
    }
}
