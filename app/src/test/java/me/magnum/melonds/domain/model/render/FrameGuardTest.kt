package me.magnum.melonds.domain.model.render

import org.junit.Assert.assertEquals
import org.junit.Test

class FrameGuardTest {

    @Test
    fun aCenteredFrameKeepsItsGuard() {
        val guard = FrameGuard(left = 64, top = 32)
        assertEquals(guard, guard.centering(0, 0))
    }

    @Test
    fun anOffCenterFrameLosesItsFarSideSoTheDsScreenIsInTheMiddle() {
        // 504 columns and 288 rows with all 248 wing columns at the right and all 96 margin rows below
        val centered = FrameGuard.NONE.centering(124, 48)
        assertEquals(FrameGuard(right = 248, bottom = 96), centered)
        assertEquals(256, centered.shownWidth(504))
        assertEquals(0f, centered.nativeLeft(504), 0f)
        assertEquals(0f, centered.nativeTop(48), 0f)

        assertEquals(FrameGuard(left = 32 + 64, right = 32, top = 32 + 20, bottom = 32), FrameGuard.all(32).centering(-32, -10))
    }
}
