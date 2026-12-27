package me.magnum.melonds.domain.model.render

import org.junit.Assert.assertEquals
import org.junit.Assert.assertSame
import org.junit.Test

class PresentFrameWrapperTest {

    @Test
    fun aOneScreenFrameIsItsOneScreensRows() {
        val frame = PresentFrameWrapper(topScreenWidth = 240, oneScreenHeight = 160)

        assertEquals(160, frame.topScreenHeight)
        assertEquals(160, frame.frameHeight)
        assertEquals(FrameTextureLayout(0, 160), frame.layout)
    }

    @Test
    fun anExpandedFrameHasItsMarginRowsToo() {
        val frame = PresentFrameWrapper(topScreenWidth = 284, topScreenMargin = 20, oneScreenHeight = 160)

        assertEquals(200, frame.topScreenHeight)
        assertEquals(200, frame.frameHeight)
    }

    @Test
    fun theDsFrameIsBothScreensAndTheGap() {
        val frame = PresentFrameWrapper(topScreenWidth = 256, topScreenMargin = 48)

        assertEquals(288, frame.topScreenHeight)
        assertEquals(482, frame.frameHeight)
        assertEquals(FrameTextureLayout(48), frame.layout)
    }

    @Test
    fun theLayoutIsMadeAgainOnlyWhenTheShapeChanges() {
        val frame = PresentFrameWrapper(topScreenMargin = 48)
        val layout = frame.layout

        assertSame(layout, frame.layout)
        frame.oneScreenHeight = 160
        assertEquals(FrameTextureLayout(48, 160), frame.layout)
    }
}
