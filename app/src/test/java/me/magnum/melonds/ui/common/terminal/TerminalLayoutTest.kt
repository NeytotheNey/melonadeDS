package me.magnum.melonds.ui.common.terminal

import androidx.compose.ui.geometry.Offset
import me.magnum.melonds.domain.model.TerminalEffects
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class TerminalLayoutTest {
    @Test
    fun eachStepHasACellUpToTheMost() {
        assertEquals(0, cellCount(-1, 24))
        assertEquals(0, cellCount(0, 24))
        assertEquals(8, cellCount(8, 24))
        assertEquals(24, cellCount(72, 24))
    }

    @Test
    fun litCellsNeverClaimNothingOrEverythingTooEarly() {
        assertEquals(0, litCellCount(0, 72, 24))
        assertEquals(1, litCellCount(1, 72, 24))
        assertEquals(7, litCellCount(21, 72, 24))
        assertEquals(23, litCellCount(71, 72, 24))
        assertEquals(24, litCellCount(72, 72, 24))
        assertEquals(8, litCellCount(9, 8, 8))
        assertEquals(0, litCellCount(1, 0, 0))
    }

    @Test
    fun equalCellsFillTheWidthExactly() {
        for (width in listOf(24, 100, 327, 859, 1080)) {
            for (cells in listOf(1, 8, 24)) {
                val row = cellRow(width, cells, 5)
                val starts = (0 until cells).map { row.start(it) }

                assertTrue(row.cellWidth > 0)
                assertEquals(0, starts.first())
                assertTrue(starts.zipWithNext().all { (a, b) -> b - a >= row.cellWidth })
                if (cells > 1) assertEquals(width, starts.last() + row.cellWidth)
            }
        }
    }

    @Test
    fun cutsTakeTheTopRightAndBottomLeftCorner() {
        val corners = cutCornerPoints(width = 100f, height = 60f, topRight = 20f, bottomLeft = 10f)

        assertEquals(listOf(Offset(0f, 0f), Offset(80f, 0f), Offset(100f, 20f), Offset(100f, 60f), Offset(10f, 60f), Offset(0f, 50f)), corners)
    }

    @Test
    fun anUncutBoxHasFourCorners() {
        assertEquals(4, cutCornerPoints(width = 100f, height = 60f, topRight = 0f, bottomLeft = 0f, inset = 2f).size)
    }

    @Test
    fun bigTextKeepsWholePixels() {
        assertEquals(1, terminalFontPixel(1f, 1f))
        assertEquals(24, terminalFontPixel(168f, 2.625f))
        assertEquals(448f, terminalBigFontPx(24), 0.01f)
    }

    @Test
    fun monoTextFollowsTheFontScaleUpToItsCap() {
        assertEquals(28f, terminalMonoFontPx(14f, 2f, 1f), 0.01f)
        assertEquals(36.4f, terminalMonoFontPx(14f, 2f, 1.3f), 0.01f)
        assertEquals(36.4f, terminalMonoFontPx(14f, 2f, 2f), 0.01f)
    }

    @Test
    fun theSystemsAnimatorScaleTurnsMotionOff() {
        assertEquals(TerminalEffects.OFF, terminalMotion(TerminalEffects.FULL, 0f).effects)
        assertEquals(TerminalEffects.LOW, terminalMotion(TerminalEffects.LOW, 0.5f).effects)
        assertTrue(terminalMotion(TerminalEffects.LOW, 1f).wipes)
    }
}
