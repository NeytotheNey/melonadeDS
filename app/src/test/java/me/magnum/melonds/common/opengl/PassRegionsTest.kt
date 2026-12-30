package me.magnum.melonds.common.opengl

import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import org.junit.Assert.assertEquals
import org.junit.Test

/** Frames at 4x with a 342 wide view, so 1368 x 1544 texels without a guard band; regions are left, top, right, bottom. */
class PassRegionsTest {

    private val regions = PassRegions()

    @Test
    fun withoutAGuardTheTopScreenAndTheGapsFirstRowsAreDrawn() {
        update(frame())

        assertRegion(regions.output, 0, 0, 1368, 770)
        assertRegion(regions.blurRows, 0, 0, 1368, 770)
        assertRegion(regions.color, 0, 0, 1368, 770)
        assertRegion(regions.filterTop, 0, 0, 1368, 770)
        // The narrow screen's 256 columns from the middle, with 2 texels around them
        assertRegion(regions.filterBottom, 170, 774, 1198, 1544)
    }

    @Test
    fun aGuardBandIsDrawnOnlyAsFarAsTheBlurReads() {
        update(guardedFrame(), blurRadius = 4f)

        assertRegion(regions.output, 254, 254, 1624, 1026)
        assertRegion(regions.blurRows, 254, 237, 1624, 1026)
        assertRegion(regions.color, 237, 237, 1624, 1026)
        assertRegion(regions.filterBottom, 426, 1030, 1454, 1800)
    }

    @Test
    fun aGuardBandBelowTheScreenIsReadByTheBlurToo() {
        val guard = FrameGuard(0, 64, 0, 64)
        update(guardedFrame(guard), blurRadius = 1.5f)

        assertRegion(regions.output, 0, 0, 1370, 770)
        assertRegion(regions.blurRows, 0, 0, 1370, 777)
        assertRegion(regions.color, 0, 0, 1377, 777)
    }

    @Test
    fun aFiltersOwnPassesReadFarther() {
        update(guardedFrame(), filterPasses = 1)

        assertRegion(regions.color, 254, 254, 1624, 1026)
        assertRegion(regions.filterTop, 249, 249, 1624, 1026)
        assertRegion(regions.filterBottom, 421, 1030, 1459, 1800)
    }

    @Test
    fun theSunReadsTwoDsPixelsAroundAndItsSoftness() {
        update(guardedFrame(), blurRadius = 4f)

        regions.updateSun(guardedFrame(), 1624, 1800, softness = 3.5f)
        assertRegion(regions.sunMask, 58, 58, 406, 256)
        assertRegion(regions.sunBlurRows, 58, 55, 406, 256)
        assertRegion(regions.sunMarch, 55, 55, 406, 256)

        regions.updateSun(guardedFrame(), 1624, 1800, softness = 0f)
        assertRegion(regions.sunMarch, 58, 58, 406, 256)
    }

    @Test
    fun effectsThatReadFarGetTheWholeTopScreen() {
        update(guardedFrame(), isTopScreenWhole = true)

        assertRegion(regions.output, 0, 0, 1624, 1026)
        assertRegion(regions.color, 0, 0, 1624, 1026)
        regions.updateSun(guardedFrame(), 1624, 1800, softness = 1f)
        assertRegion(regions.sunMarch, 0, 0, 406, 256)
    }

    @Test
    fun theBottomScreenShowsAllColumnsWhenItIsTheWideOne() {
        update(guardedFrame(), isBottomScreenWide = true)

        assertRegion(regions.output, 254, 254, 1624, 1026)
        assertRegion(regions.filterBottom, 254, 1030, 1624, 1800)
    }

    @Test
    fun lookingAroundTheNarrowScreenCanBeInTheGuardBand() {
        // The view is 60 columns right of the native screen, so that starts 17 columns into the guard band
        val frame = guardedFrame(offsetX = 60)
        update(frame)
        assertRegion(regions.output, 254, 254, 1624, 1026)
        // From the native columns to the middle of what's shown, for a frame without the camera's window
        assertRegion(regions.filterBottom, 186, 1030, 1454, 1800)

        update(frame, isBottomScreenWide = true)
        assertRegion(regions.output, 186, 254, 1624, 1026)
        assertRegion(regions.filterBottom, 186, 1030, 1624, 1800)
    }

    @Test
    fun aNativeScreenOffTheFrameStillHasTheEdgeColumn() {
        update(frame(offsetX = 400))

        assertRegion(regions.filterBottom, 0, 774, 1198, 1544)
    }

    @Test
    fun aGuardWiderThanTheFrameLeavesAScreen() {
        // As the quads have it (FrameGuard.coercedTo)
        update(frame(guard = FrameGuard(200, 0, 0, 0)))

        assertRegion(regions.output, 342, 0, 1368, 770)
    }

    @Test
    fun aOneScreenFrameIsDrawnWhole() {
        val frame = PresentFrameWrapper(isValidFrame = true, textureWidth = 960, textureHeight = 640, topScreenWidth = 240, oneScreenHeight = 160)
        regions.update(frame, 960, 640, isBottomScreenWide = false, isTopScreenWhole = false, blurRadius = 0f, filterPasses = 0)

        assertRegion(regions.output, 0, 0, 960, 640)
        assertEquals(0, regions.filterBottom.height)
    }

    private fun frame(guard: FrameGuard = FrameGuard.NONE, offsetX: Int = 0) = PresentFrameWrapper(
        isValidFrame = true, textureWidth = 1368, textureHeight = 1544, topScreenWidth = 342, topScreenGuard = guard, nativeGuard = guard.centering(offsetX, 0),
    )

    // 64 more columns and rows on two sides: 1624 x 1800 texels
    private fun guardedFrame(guard: FrameGuard = FrameGuard(64, 0, 64, 0), offsetX: Int = 0) = PresentFrameWrapper(
        isValidFrame = true, textureWidth = 1624, textureHeight = 1800, topScreenWidth = 406, topScreenMargin = 32, topScreenGuard = guard,
        nativeGuard = guard.centering(offsetX, 0),
    )

    private fun update(
        frame: PresentFrameWrapper,
        isBottomScreenWide: Boolean = false,
        isTopScreenWhole: Boolean = false,
        blurRadius: Float = 0f,
        filterPasses: Int = 0,
    ) = regions.update(frame, frame.textureWidth, frame.textureHeight, isBottomScreenWide, isTopScreenWhole, blurRadius, filterPasses)

    private fun assertRegion(region: PassRegion, left: Int, top: Int, right: Int, bottom: Int) {
        assertEquals(listOf(left, top, right, bottom), listOf(region.left, region.top, region.right, region.bottom))
    }
}
