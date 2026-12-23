package me.magnum.melonds.ui.common.terminal

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.dp
import me.magnum.melonds.domain.model.TerminalEffects
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.sqrt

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
    fun insetCutsStayInsideTheOuterOnesHoweverLargeTheyAre() {
        val inset = 7f
        val sqrt2 = sqrt(2f)
        // Small, in the band just under the height where the diagonal leaves through the bottom, the height itself, and past it
        for (cut in listOf(20f, 52f, 55f, 60f, 80f)) {
            for ((topRight, bottomLeft) in listOf(cut to 0f, 0f to cut, cut to cut)) {
                val corners = cutCornerPoints(width = 200f, height = 60f, topRight, bottomLeft, inset)
                val outerRight = 200f - topRight.coerceAtMost(60f)
                val outerLeft = 60f - bottomLeft.coerceAtMost(60f)

                assertTrue(corners.size > 2)
                corners.forEach {
                    assertTrue("$it for $cut", it.x in 6.99f..193.01f && it.y in 6.99f..53.01f)
                    assertTrue("$it for $cut", (outerRight - (it.x - it.y)) / sqrt2 >= inset - 0.01f)
                    assertTrue("$it for $cut", (outerLeft - (it.y - it.x)) / sqrt2 >= inset - 0.01f)
                }
                // A cut is moved in by exactly the inset, not further
                if (topRight > 0f) assertEquals(inset, corners.minOf { (outerRight - (it.x - it.y)) / sqrt2 }, 0.01f)
                if (bottomLeft > 0f) assertEquals(inset, corners.minOf { (outerLeft - (it.y - it.x)) / sqrt2 }, 0.01f)
            }
        }
    }

    @Test
    fun aBoxSmallerThanItsInsetHasNoArea() {
        assertEquals(listOf(Offset(5f, 5f)), cutCornerPoints(width = 10f, height = 10f, topRight = 4f, bottomLeft = 4f, inset = 6f))
    }

    @Test
    fun playKeepsItsLettersOffTheCut() {
        with(Density(1f)) {
            // The mockup's button is tall enough for the side padding alone, a shorter one is not
            assertEquals(0, playEndRoom(cut = 55.8.dp, fontPixel = 10, height = 148))
            assertEquals(10, playEndRoom(cut = 55.8.dp, fontPixel = 10, height = 120))
        }
    }

    @Test
    fun onlySmallLettersNeedRoomBelowTheLine() {
        assertEquals(12, bigBoxFontPixels("PAUSED 2"))
        assertEquals(14, bigBoxFontPixels("melonadeDS"))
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
