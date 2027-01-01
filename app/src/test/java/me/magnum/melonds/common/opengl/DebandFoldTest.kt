package me.magnum.melonds.common.opengl

import me.magnum.melonds.domain.model.VideoFiltering
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** The Fold inner screen at 8x: a 3408x3088 frame texture shown in about 4.5 Mpx of screens. */
class DebandFoldTest {

    private val frameTexels = 3408L * 3088L
    private val drawnPixels = 4_500_000L

    @Test
    fun foldsWhenEverythingAllowsIt() {
        assertTrue(shouldFoldDeband(isSwitchOn = true, canFilterFold = true, drawnPixels, frameTexels))
    }

    @Test
    fun switchOffKeepsThePrePass() {
        assertFalse(shouldFoldDeband(isSwitchOn = false, canFilterFold = true, drawnPixels, frameTexels))
    }

    @Test
    fun aFilterThatCantTakeItKeepsThePrePass() {
        assertFalse(shouldFoldDeband(isSwitchOn = true, canFilterFold = false, drawnPixels, frameTexels))
    }

    @Test
    fun screensDrawingAsManyPixelsAsTheFrameHasTexelsKeepThePrePass() {
        assertFalse(shouldFoldDeband(isSwitchOn = true, canFilterFold = true, frameTexels, frameTexels))
    }

    @Test
    fun anUpscaledFrameKeepsThePrePass() {
        // 1x frame (256x390) on a 1080x2400 phone's two screens
        assertFalse(shouldFoldDeband(isSwitchOn = true, canFilterFold = true, 1_440_000L, 256L * 390L))
    }

    @Test
    fun oneFewerPixelThanTexelsFolds() {
        assertTrue(shouldFoldDeband(isSwitchOn = true, canFilterFold = true, frameTexels - 1, frameTexels))
    }

    @Test
    fun nothingDrawnKeepsThePrePass() {
        assertFalse(shouldFoldDeband(isSwitchOn = true, canFilterFold = true, 0L, frameTexels))
    }

    @Test
    fun withLuaEffectsTheBottomScreenGoesByItsOwnPartOfThePass() {
        fun leavesBottom(drawnPixels: Int, scale: Int, isBottomScreenWide: Boolean) =
            leavesBottomDeband(listOf(bottomDraw(drawnPixels)), bottomTexels(scale, isBottomScreenWide))
        // 640x480 of bottom screen: 1028x770 texels at 4x, 516x386 at 2x
        assertTrue(leavesBottom(640 * 480, scale = 4, isBottomScreenWide = false))
        assertFalse(leavesBottom(640 * 480, scale = 2, isBottomScreenWide = false))
        // As the wide screen all 342 columns are drawn
        assertFalse(leavesBottom(1280 * 720, scale = 4, isBottomScreenWide = false))
        assertTrue(leavesBottom(1280 * 720, scale = 4, isBottomScreenWide = true))
    }

    @Test
    fun aBottomScreenThatDoesntFoldWithoutTheEffectKeepsThePass() {
        assertFalse(leavesBottomDeband(listOf(bottomDraw(640 * 480, foldsDeband = false)), passTexels = 1028L * 770))
    }

    @Test
    fun everySurfaceWithTheBottomScreenHasToFold() {
        val passTexels = 1028L * 770
        assertTrue(leavesBottomDeband(listOf(bottomDraw(320 * 240), bottomDraw(640 * 480)), passTexels))
        assertFalse(leavesBottomDeband(listOf(bottomDraw(320 * 240), bottomDraw(640 * 480, foldsDeband = false)), passTexels))
        // Together they draw more than the pass
        assertFalse(leavesBottomDeband(listOf(bottomDraw(640 * 480), bottomDraw(900 * 675)), passTexels))
    }

    @Test
    fun aSurfaceWithoutTheBottomScreenHasNoSay() {
        assertTrue(leavesBottomDeband(listOf(bottomDraw(0, foldsDeband = false), bottomDraw(640 * 480)), passTexels = 1028L * 770))
        assertFalse(leavesBottomDeband(listOf(bottomDraw(0)), passTexels = 1028L * 770))
    }

    private fun bottomDraw(pixels: Int, foldsDeband: Boolean = true) = BottomDraw().also {
        it.pixels = pixels.toLong()
        it.foldsDeband = foldsDeband
    }

    // What the deband pass would draw of the bottom screen of a [scale] times bigger frame with a 342 wide view
    private fun bottomTexels(scale: Int, isBottomScreenWide: Boolean): Long {
        val frame = PresentFrameWrapper(textureWidth = 342 * scale, textureHeight = 386 * scale, topScreenWidth = 342)
        val regions = PassRegions()
        regions.update(frame, frame.textureWidth, frame.textureHeight, isBottomScreenWide, isTopScreenWhole = false, blurRadius = 0f, filterPasses = 0)
        return regions.filterBottom.texels
    }

    @Test
    fun onlySharpAndLinearCanFold() {
        val foldable = VideoFiltering.values().filter { VideoFilterShaderProvider.getFilter(it, deband = true).canFoldDeband }
        assertEquals(setOf(VideoFiltering.SHARP, VideoFiltering.LINEAR), foldable.toSet())
        // Deband is a flag now, not a pre-pass in the list
        assertTrue(VideoFilterShaderProvider.getFilter(VideoFiltering.SHARP, deband = true).prePasses.isEmpty())
        assertTrue(VideoFilterShaderProvider.getFilter(VideoFiltering.MMPX, deband = true).deband)
    }
}
