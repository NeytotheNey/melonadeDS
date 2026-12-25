package me.magnum.melonds.ui.emulator.render

import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_BOTTOM
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_TOP
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class DrawnPicturesTest {

    private val both = OVERLAY_SCREEN_TOP or OVERLAY_SCREEN_BOTTOM
    private val drawn = PresentFrameWrapper(
        isValidFrame = true,
        textureId = 1,
        textureWidth = 1024,
        textureHeight = 1544,
        halvesAt1x = OVERLAY_SCREEN_BOTTOM,
        scaleAt1x = 4,
        halfScaleAt1x = 1,
        frameSequence = 10,
        topPictureId = 5,
        bottomPictureId = 6,
    )
    // The next frame is in another texture
    private val next = drawn.copy(textureId = 2, frameSequence = 11)

    private fun isSkipped(
        frame: PresentFrameWrapper,
        last: PresentFrameWrapper = drawn,
        shownScreens: Int = both,
        hadLuaEffect: Boolean = false,
        hasLuaEffect: Boolean = false,
    ): Boolean {
        val pictures = DrawnPictures()
        pictures.remember(last, shownScreens, hadLuaEffect)
        return pictures.areShownBy(frame, shownScreens, hasLuaEffect)
    }

    @Test
    fun sameIdsSkip() {
        assertTrue(isSkipped(next))
    }

    @Test
    fun aChangedShownScreenDraws() {
        assertFalse(isSkipped(next.copy(topPictureId = 7)))
        assertFalse(isSkipped(next.copy(bottomPictureId = 7)))
        assertFalse(isSkipped(next.copy(bottomPictureId = 7), shownScreens = OVERLAY_SCREEN_BOTTOM))
    }

    @Test
    fun aChangedScreenThatIsNotShownSkips() {
        assertTrue(isSkipped(next.copy(topPictureId = 7), shownScreens = OVERLAY_SCREEN_BOTTOM))
        assertTrue(isSkipped(next.copy(topPictureId = 0), last = drawn.copy(topPictureId = 0), shownScreens = OVERLAY_SCREEN_BOTTOM))
        assertTrue(isSkipped(next.copy(bottomPictureId = 7), shownScreens = OVERLAY_SCREEN_TOP))
    }

    @Test
    fun anUnknownPictureDraws() {
        assertFalse(isSkipped(next.copy(topPictureId = 0)))
        assertFalse(isSkipped(next.copy(bottomPictureId = 0), last = drawn.copy(bottomPictureId = 0)))
    }

    @Test
    fun luaDrawingsOnAShownScreenNowOrBeforeDraw() {
        val overlayOnTop = OVERLAY_SCREEN_TOP
        assertFalse(isSkipped(next.copy(overlayTextureId = 3, overlayScreens = overlayOnTop)))
        assertFalse(isSkipped(next, last = drawn.copy(overlayTextureId = 3, overlayScreens = overlayOnTop)))
        assertTrue(isSkipped(next.copy(overlayTextureId = 3, overlayScreens = overlayOnTop), shownScreens = OVERLAY_SCREEN_BOTTOM))
        // The slot keeps its overlay texture after the drawings are gone
        assertTrue(isSkipped(next.copy(overlayTextureId = 3, overlayScreens = 0)))
    }

    @Test
    fun aLuaEffectNowOrBeforeDraws() {
        assertFalse(isSkipped(next, hasLuaEffect = true))
        assertFalse(isSkipped(next, hadLuaEffect = true))
    }

    @Test
    fun changed1xFieldsDraw() {
        assertFalse(isSkipped(next.copy(halvesAt1x = 0)))
        assertFalse(isSkipped(next.copy(scaleAt1x = 5)))
        assertFalse(isSkipped(next.copy(halfScaleAt1x = 2)))
    }

    @Test
    fun aChangedTextureSizeDraws() {
        assertFalse(isSkipped(next.copy(textureWidth = 1280)))
        assertFalse(isSkipped(next.copy(textureHeight = 1930)))
    }

    @Test
    fun nothingDrawnOrAnInvalidFrameDraws() {
        val pictures = DrawnPictures()
        assertFalse(pictures.areShownBy(next, both, false))
        pictures.remember(drawn, both, false)
        assertFalse(pictures.areShownBy(next.copy(isValidFrame = false), both, false))
        pictures.forget()
        assertFalse(pictures.areShownBy(next, both, false))
    }
}
