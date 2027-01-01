package me.magnum.melonds.common.opengl

import me.magnum.melonds.domain.model.VideoFiltering
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_BOTTOM
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_TOP
import me.magnum.melonds.domain.model.render.TiltShift
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Test

/** Two renderers of one present: the second draws the first one's output only when all their inputs are equal. */
class SharedPrePassOutputTest {

    private companion object {
        const val BOTH_SCREENS = OVERLAY_SCREEN_TOP or OVERLAY_SCREEN_BOTTOM
    }

    private val shared = SharedPrePassOutput()
    private val firstOutput = FilterOutput()

    private fun inputs() = PrePassInputs(
        filtering = VideoFiltering.NONE,
        screenColors = ScreenColors.DS,
        deband = true,
        isBottomScreenWide = false,
        tiltShift = TiltShift(top = 1f, bottom = 1f, center = 0.5f, width = 0.2f, radius = 2f),
    )

    private fun find(inputs: PrePassInputs) = shared.find(inputs, foldsDeband = false, BOTH_SCREENS)

    @Test
    fun equalInputsOfAnotherRendererGetTheOutput() {
        shared.offer(inputs(), firstOutput)
        assertSame(firstOutput, find(inputs()))
    }

    @Test
    fun anotherFilterRunsItsOwn() {
        shared.offer(inputs(), firstOutput)
        assertNull(find(inputs().apply { filtering = VideoFiltering.LINEAR }))
    }

    @Test
    fun otherScreenColorsRunItsOwn() {
        shared.offer(inputs(), firstOutput)
        assertNull(find(inputs().apply { screenColors = ScreenColors.NONE }))
    }

    @Test
    fun aSwappedLayoutRunsItsOwn() {
        shared.offer(inputs(), firstOutput)
        assertNull(find(inputs().apply { isBottomScreenWide = true }))
    }

    @Test
    fun withoutLuaPassesOnlyARendererThatFoldsTooGetsAFoldedOutput() {
        shared.offer(inputs(), firstOutput)
        assertNull(shared.find(inputs(), foldsDeband = true, BOTH_SCREENS))
        firstOutput.screensToDeband = BOTH_SCREENS
        assertSame(firstOutput, shared.find(inputs(), foldsDeband = true, BOTH_SCREENS))
        assertNull(shared.find(inputs(), foldsDeband = false, BOTH_SCREENS))
    }

    @Test
    fun withLuaPassesARendererThatDoesntFoldGetsOnlyWhatIsDebanded() {
        firstOutput.hasLuaPasses = true
        shared.offer(inputs(), firstOutput)
        assertSame(firstOutput, shared.find(inputs(), foldsDeband = true, BOTH_SCREENS))
        assertSame(firstOutput, shared.find(inputs(), foldsDeband = false, BOTH_SCREENS))
        firstOutput.screensToDeband = OVERLAY_SCREEN_BOTTOM
        assertSame(firstOutput, shared.find(inputs(), foldsDeband = true, BOTH_SCREENS))
        assertNull(shared.find(inputs(), foldsDeband = false, BOTH_SCREENS))
        assertSame(firstOutput, shared.find(inputs(), foldsDeband = false, OVERLAY_SCREEN_TOP))
    }

    @Test
    fun anotherLuaEffectRunsItsOwn() {
        shared.offer(inputs(), firstOutput)
        assertNull(find(inputs().apply { tiltShift = null }))
    }

    @Test
    fun theFirstOfferStays() {
        shared.offer(inputs(), firstOutput)
        shared.offer(inputs().apply { isBottomScreenWide = true }, FilterOutput())
        assertSame(firstOutput, find(inputs()))
    }

    @Test
    fun aNewPresentForgetsTheOutput() {
        shared.offer(inputs(), firstOutput)
        shared.clear()
        assertNull(find(inputs()))
    }

    @Test
    fun nothingOfferedFindsNothing() {
        assertNull(find(inputs()))
    }
}
