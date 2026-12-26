package me.magnum.melonds.ui.layouteditor

import me.magnum.melonds.domain.model.Rect
import org.junit.Assert.assertEquals
import org.junit.Test

class LayoutEditorGroupMathTest {

    @Test
    fun boundsSpanAllControls() {
        val rects = listOf(Rect(0, 100, 50, 50), Rect(950, 80, 50, 50), Rect(400, 300, 20, 10))
        assertEquals(Rect(0, 80, 1000, 230), LayoutEditorGroupMath.boundsOf(rects))
    }

    // Offsets

    @Test
    fun anOffsetThatFitsIsKept() {
        assertEquals(30, LayoutEditorGroupMath.clampOffset(30, start = 100, length = 200, limit = 1000))
        assertEquals(-100, LayoutEditorGroupMath.clampOffset(-100, start = 100, length = 200, limit = 1000))
    }

    @Test
    fun anOffsetStopsWhereTheGroupReachesAnEdge() {
        assertEquals(-100, LayoutEditorGroupMath.clampOffset(-150, start = 100, length = 200, limit = 1000))
        assertEquals(700, LayoutEditorGroupMath.clampOffset(900, start = 100, length = 200, limit = 1000))
    }

    @Test
    fun aGroupAsWideAsTheEditorDoesNotMove() {
        assertEquals(0, LayoutEditorGroupMath.clampOffset(40, start = 0, length = 1000, limit = 1000))
        assertEquals(0, LayoutEditorGroupMath.clampOffset(-40, start = 0, length = 1000, limit = 1000, step = 48))
    }

    @Test
    fun aSnappedOffsetGoesBackInWholeGridCells() {
        assertEquals(-92, LayoutEditorGroupMath.clampOffset(-140, start = 100, length = 200, limit = 1000, step = 48))
        assertEquals(672, LayoutEditorGroupMath.clampOffset(720, start = 100, length = 200, limit = 1000, step = 48))
    }

    @Test
    fun aGroupBiggerThanTheEditorAlignsWithItsStart() {
        assertEquals(-50, LayoutEditorGroupMath.clampOffset(10, start = 50, length = 1200, limit = 1000))
    }

    // Scales

    @Test
    fun theScaleChangesByTheStepWhileAllControlsHaveRoom() {
        val controls = listOf(ScalableWidth(100, 50f, 1000f), ScalableWidth(200, 50f, 1000f))
        assertEquals(1.25f, LayoutEditorGroupMath.stepScale(1f, 0.25f, controls), 0f)
        assertEquals(0.75f, LayoutEditorGroupMath.stepScale(1f, -0.25f, controls), 0f)
    }

    @Test
    fun theScaleStopsAtTheFirstControlToReachItsLimit() {
        val controls = listOf(ScalableWidth(100, 80f, 1000f), ScalableWidth(400, 80f, 500f))
        assertEquals(1.25f, LayoutEditorGroupMath.stepScale(1f, 0.5f, controls), 0f)
        assertEquals(0.8f, LayoutEditorGroupMath.stepScale(1f, -0.5f, controls), 0f)
    }

    @Test
    fun aControlAlreadyPastItsLimitOnlyScalesBack() {
        val controls = listOf(ScalableWidth(40, 80f, 1000f))
        assertEquals(1f, LayoutEditorGroupMath.stepScale(1f, -0.1f, controls), 0f)
        assertEquals(2f, LayoutEditorGroupMath.stepScale(1f, 0.1f, controls), 0f)
    }
}
