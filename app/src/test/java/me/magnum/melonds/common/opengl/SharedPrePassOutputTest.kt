package me.magnum.melonds.common.opengl

import me.magnum.melonds.domain.model.VideoFiltering
import me.magnum.melonds.domain.model.render.TiltShift
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Test

/** Two renderers of one present: the second draws the first one's output only when all their inputs are equal. */
class SharedPrePassOutputTest {

    private val shared = SharedPrePassOutput()
    private val firstOutput = FilterOutput()

    private fun inputs() = PrePassInputs(
        filtering = VideoFiltering.NONE,
        screenColors = ScreenColors.DS,
        deband = true,
        isBottomScreenWide = false,
        foldDeband = false,
        tiltShift = TiltShift(top = 1f, bottom = 1f, center = 0.5f, width = 0.2f, radius = 2f),
    )

    @Test
    fun equalInputsOfAnotherRendererGetTheOutput() {
        shared.offer(inputs(), firstOutput)
        assertSame(firstOutput, shared.find(inputs()))
    }

    @Test
    fun anotherFilterRunsItsOwn() {
        shared.offer(inputs(), firstOutput)
        assertNull(shared.find(inputs().apply { filtering = VideoFiltering.LINEAR }))
    }

    @Test
    fun otherScreenColorsRunItsOwn() {
        shared.offer(inputs(), firstOutput)
        assertNull(shared.find(inputs().apply { screenColors = ScreenColors.NONE }))
    }

    @Test
    fun aSwappedLayoutRunsItsOwn() {
        shared.offer(inputs(), firstOutput)
        assertNull(shared.find(inputs().apply { isBottomScreenWide = true }))
    }

    @Test
    fun foldedDebandRunsItsOwn() {
        shared.offer(inputs(), firstOutput)
        assertNull(shared.find(inputs().apply { foldDeband = true }))
    }

    @Test
    fun anotherLuaEffectRunsItsOwn() {
        shared.offer(inputs(), firstOutput)
        assertNull(shared.find(inputs().apply { tiltShift = null }))
    }

    @Test
    fun theFirstOfferStays() {
        shared.offer(inputs(), firstOutput)
        shared.offer(inputs().apply { isBottomScreenWide = true }, FilterOutput())
        assertSame(firstOutput, shared.find(inputs()))
    }

    @Test
    fun aNewPresentForgetsTheOutput() {
        shared.offer(inputs(), firstOutput)
        shared.clear()
        assertNull(shared.find(inputs()))
    }

    @Test
    fun nothingOfferedFindsNothing() {
        assertNull(shared.find(inputs()))
    }
}
