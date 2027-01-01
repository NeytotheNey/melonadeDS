package me.magnum.melonds.common.opengl

import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.camera.CameraScreen
import me.magnum.melonds.domain.model.camera.WideWindow
import me.magnum.melonds.domain.model.layout.getScreensDrawing
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.ceil
import kotlin.math.floor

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

    // The radius pass draws the color's region: the horizontal taps from its pass's texels and the vertical ones from the output's are in it
    @Test
    fun theBlurReadsItsRadiusWhereItIsDrawn() {
        // The texel that a tap [offset] texels from the middle of [texel] reads
        fun tap(texel: Int, offset: Float, size: Int) = floor(texel + 0.5f + offset).toInt().coerceIn(0, size - 1)
        for (frame in listOf(frame(), guardedFrame(), lookingFrame(null), lookingFrame(window(100.5f, 40.25f, 342f, 192f)))) {
            val screenRows = frame.textureHeight * frame.topScreenHeight / frame.frameHeight
            for (blurRadius in listOf(0.3f, 1.5f, 4f, 12f)) {
                update(frame, blurRadius = blurRadius)
                val reach = blurRadius * frame.textureHeight / frame.frameHeight
                val (color, rows, output) = Triple(regions.color, regions.blurRows, regions.output)
                assertTrue(tap(rows.left, -reach, frame.textureWidth) >= color.left && tap(rows.right - 1, reach, frame.textureWidth) < color.right)
                assertTrue(rows.top >= color.top && rows.bottom <= color.bottom)
                assertTrue(output.left >= color.left && output.right <= color.right)
                assertTrue(tap(output.top, -reach, screenRows) >= color.top && tap(output.bottom - 1, reach, screenRows) < color.bottom)
            }
        }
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

    // 6 DS pixels are drawn around the window, then come the shader's 2 texels
    @Test
    fun lookingAroundOnlyTheWindowIsDrawn() {
        update(lookingFrame(window(100f, 40f, 342f, 192f)), blurRadius = 4f)
        assertRegion(regions.output, 630, 262, 2050, 1082)
        assertRegion(regions.blurRows, 630, 245, 2050, 1099)
        assertRegion(regions.color, 613, 245, 2067, 1099)

        // Between two columns and rows it has both
        update(lookingFrame(window(100.5f, 40.25f, 342f, 192f)))
        assertRegion(regions.output, 630, 262, 2054, 1086)
    }

    @Test
    fun aWindowAtTheFramesEdgeHasNoRoomPastIt() {
        update(lookingFrame(window(0f, 0f, 342f, 192f)))
        assertRegion(regions.output, 254, 126, 1650, 922)

        update(lookingFrame(window(206f, 96f, 342f, 192f)))
        assertRegion(regions.output, 1054, 486, 2448, 1282)
    }

    @Test
    fun aWindowPastTheFramesEdgeIsShownAtTheEdge() {
        update(lookingFrame(window(-50f, -50f, 342f, 192f)))
        assertRegion(regions.output, 254, 126, 1650, 922)

        update(lookingFrame(window(300f, 200f, 342f, 192f)))
        assertRegion(regions.output, 1054, 486, 2448, 1282)
    }

    @Test
    fun aZoomedOutWindowIsBigger() {
        update(lookingFrame(window(60f, 24f, 427.5f, 240f)))
        assertRegion(regions.output, 470, 198, 2234, 1210)

        update(lookingFrame(window(0f, 0f, 548f, 288f)))
        assertRegion(regions.output, 254, 126, 2448, 1282)
    }

    @Test
    fun lookingAroundTheNarrowTopScreenIsDrawnPastTheWindow() {
        // The native screen is at column 123 and row 32, 36 columns past the window's left edge
        val frame = lookingFrame(window(100f, 40f, 342f, 192f))
        update(frame, isBottomScreenWide = true)
        assertRegion(regions.output, 490, 126, 2050, 1082)
        assertRegion(regions.filterBottom, 490, 1286, 2050, 2056)

        update(frame)
        assertRegion(regions.filterBottom, 490, 1286, 1866, 2056)
    }

    @Test
    fun aFrameWithoutAWindowOfItsOwnIsDrawnAsFarAsItShows() {
        update(lookingFrame(null))
        assertRegion(regions.output, 254, 126, 1754, 898)

        // One from before a width change
        update(lookingFrame(WideWindow(342, 426, 40f, 342f, 288, 48f, 192f)))
        assertRegion(regions.output, 254, 126, 2448, 1282)
    }

    @Test
    fun atRestAWindowOfAllThatShowsChangesNothing() {
        val centered = WideWindow.centered(342, 342)
        update(frame().apply { wideWindow = centered }, blurRadius = 4f)
        assertRegion(regions.output, 0, 0, 1368, 770)

        update(guardedFrame().apply { wideWindow = centered }, blurRadius = 4f)
        assertRegion(regions.output, 254, 254, 1624, 1026)
        assertRegion(regions.color, 237, 237, 1624, 1026)
    }

    @Test
    fun theRegionsAreKeptWhileTheWindowMovesInTheSlack() {
        update(lookingFrame(window(100f, 40f, 342f, 192f)))

        assertTrue(regions.covers(lookingFrame(window(100f, 40f, 342f, 192f))))
        assertTrue(regions.covers(lookingFrame(window(106f, 34f, 342f, 192f))))
        assertFalse(regions.covers(lookingFrame(window(106.1f, 40f, 342f, 192f))))
        assertFalse(regions.covers(lookingFrame(window(100f, 33.9f, 342f, 192f))))
        // Zooming in stays inside, zooming out and losing the window don't
        assertTrue(regions.covers(lookingFrame(window(110f, 50f, 300f, 168f))))
        assertFalse(regions.covers(lookingFrame(window(90f, 36f, 362f, 203f))))
        assertFalse(regions.covers(lookingFrame(null)))
    }

    @Test
    fun aTopScreenDrawnWholeIsKeptWhereverTheWindowGoes() {
        update(lookingFrame(window(100f, 40f, 342f, 192f)), isTopScreenWhole = true)
        assertRegion(regions.output, 0, 0, 2448, 1282)
        assertTrue(regions.covers(lookingFrame(window(0f, 0f, 342f, 192f))))
        assertTrue(regions.covers(lookingFrame(window(0f, 0f, 548f, 288f))))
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

        // EXPAND's camera moves a window over it
        frame.wideWindow = WideWindow(240, 300, 20f, 240f, 200, 10f, 160f, showHeight = 160, screen = CameraScreen.GBA)
        assertTrue(regions.covers(frame))
    }

    @Test
    fun theScreensQuadsStayInsideTheRegions() {
        val guards = listOf(FrameGuard.NONE, FrameGuard.all(64), FrameGuard(64, 0, 64, 0), FrameGuard(0, 64, 0, 64), FrameGuard(32, 0, 0, 0), FrameGuard(0, 0, 0, 48))
        var checked = 0
        for (shownWidth in listOf(256, 342, 426, 512, 768)) for (shownMargin in listOf(0, 16, 48)) for (guard in guards) {
            for ((offsetX, offsetY) in listOf(0 to 0, 60 to 24, -90 to -30, 248 to 96)) for (window in windows(shownWidth, shownMargin, offsetX, offsetY)) {
                for (scale in 1..8) for (isSwapped in listOf(false, true)) for (isWideLayout in listOf(false, true)) {
                    val frame = sweptFrame(shownWidth, shownMargin, guard, offsetX, offsetY, window, scale)
                    update(frame, isBottomScreenWide = isSwapped)
                    checkQuads(frame, isSwapped, isWideLayout)
                    checked++
                }
            }
        }
        assertEquals(5 * 3 * 6 * 4 * 8 * 8 * 2 * 2, checked)
    }

    @Test
    fun aCoveredWindowsQuadsStayInsideTheRegionsOfTheOneBefore() {
        var kept = 0
        var left = 0
        for (guard in listOf(FrameGuard.NONE, FrameGuard(64, 0, 32, 0))) for (window in windows(548, 48, 87, 48).filterNotNull()) {
            for (dx in -8..8) for (dy in -8..8 step 4) for (zoom in listOf(0.98f, 1f, 1.02f)) for (scale in 1..4) for (isSwapped in listOf(false, true)) {
                update(sweptFrame(548, 48, guard, 87, 48, window, scale), isBottomScreenWide = isSwapped)
                val moved = window.copy(x = window.x + dx * 0.9f, y = window.y + dy * 0.9f, width = window.width * zoom, height = window.height * zoom)
                val frame = sweptFrame(548, 48, guard, 87, 48, moved, scale)
                if (regions.covers(frame)) {
                    checkQuads(frame, isSwapped, isWideLayout = false)
                    kept++
                } else {
                    left++
                }
            }
        }
        assertTrue("$kept kept, $left left", kept > 1000 && left > 1000)
    }

    // No window, then the shown part whole and a smaller window in its corners and at a fraction of a column
    private fun windows(width: Int, margin: Int, offsetX: Int, offsetY: Int): List<WideWindow?> {
        val rows = 192 + 2 * margin
        fun window(x: Float, y: Float, windowWidth: Float, windowHeight: Float) =
            WideWindow(342, width, x, windowWidth, rows, y, windowHeight, frameOffsetX = offsetX, frameOffsetY = offsetY)
        val smallWidth = width * 0.6f
        val smallHeight = rows * 0.6f
        val right = width - smallWidth
        val bottom = rows - smallHeight
        return listOf(
            null, window(0f, 0f, width.toFloat(), rows.toFloat()), window(0f, 0f, smallWidth, smallHeight), window(right, 0f, smallWidth, smallHeight),
            window(0f, bottom, smallWidth, smallHeight), window(right, bottom, smallWidth, smallHeight),
            window(right * 0.37f, bottom * 0.37f, smallWidth, smallHeight), window(right / 2, bottom / 2, smallWidth, smallHeight),
        )
    }

    // As FrameRenderCoordinator fills it
    private fun sweptFrame(shownWidth: Int, shownMargin: Int, guard: FrameGuard, offsetX: Int, offsetY: Int, window: WideWindow?, scale: Int): PresentFrameWrapper {
        val nativeGuard = guard.centering(offsetX, offsetY)
        return PresentFrameWrapper(
            isValidFrame = true, topScreenWidth = shownWidth + guard.left + guard.right, topScreenMargin = shownMargin + (guard.top + guard.bottom) / 2,
            topScreenGuard = if (window != null) guard else nativeGuard, nativeGuard = nativeGuard, wideWindow = window,
        ).apply {
            textureWidth = topScreenWidth * scale
            textureHeight = frameHeight * scale
        }
    }

    // What DSRenderer.updateScreenCoordinates makes of the drawing, and the texel past it that a screen shader reads
    private fun checkQuads(frame: PresentFrameWrapper, isSwapped: Boolean, isWideLayout: Boolean) {
        val drawing = getScreensDrawing(
            Rect(0, 0, 1280, 720), Rect(1280, 0, 640, 480), frame.topScreenWidth, isWideLayout, isSwapped, 1920f, frame.wideWindow, frame.topScreenMargin, frame.topScreenGuard,
        )
        val layout = frame.layout
        val top = drawing.topScreen!!
        val bottom = drawing.bottomScreen!!
        val what = "$frame swapped $isSwapped wide $isWideLayout"
        checkInside(what, regions.output, frame, top.leftU, top.rightU, layout.topScreenV(top.topRow), layout.topScreenV(top.bottomRow))
        checkInside(what, regions.filterBottom, frame, bottom.leftU, bottom.rightU, layout.bottomScreenV(bottom.topRow), layout.bottomScreenV(bottom.bottomRow))
    }

    private fun checkInside(what: String, region: PassRegion, frame: PresentFrameWrapper, leftU: Float, rightU: Float, topV: Float, bottomV: Float) {
        // Coordinates off the texture read its edge texel
        fun first(coordinate: Float, size: Int) = (floor(coordinate * size).toInt() - 1).coerceIn(0, size - 1)
        fun end(coordinate: Float, size: Int) = (ceil(coordinate * size).toInt() + 1).coerceIn(1, size)
        val left = first(leftU, frame.textureWidth)
        val right = end(rightU, frame.textureWidth)
        val top = first(topV, frame.textureHeight)
        val bottom = end(bottomV, frame.textureHeight)
        if (left < region.left || right > region.right || top < region.top || bottom > region.bottom) {
            throw AssertionError("$left, $top, $right, $bottom isn't inside ${region.left}, ${region.top}, ${region.right}, ${region.bottom}: $what")
        }
    }

    // The vignette's shape: the camera's window keeps its place in the game when a look makes the frame bigger and moves it
    @Test
    fun theShownPartGoesWithTheWindow() {
        val atRest = frame().apply { wideWindow = window(0f, 0f, 342f, 192f) }
        assertShown(atRest, 0f, 342f, 0f, 192f)

        // 548 x 288, 87 columns right of and 48 rows below the middle, with a guard band on the left and on top
        val looking = sweptFrame(548, 48, FrameGuard(64, 0, 32, 0), 87, 48, window(16f, 0f, 342f, 192f), 4)
        assertShown(looking, 80f, 422f, 32f, 224f)
        assertEquals(atRest.nativeLeft - atRest.shownLeft, looking.nativeLeft - looking.shownLeft, 0f)
        assertEquals(atRest.nativeTop - atRest.shownTop, looking.nativeTop - looking.shownTop, 0f)

        // Without a window the DS rows of the part that has the native screen in the middle
        assertShown(sweptFrame(548, 48, FrameGuard(64, 0, 32, 0), 87, 48, null, 4), 64f, 438f, 32f, 224f)
        assertShown(guardedFrame(), 64f, 406f, 64f, 256f)
        // A GBA game's, whose screen has 160 rows
        assertShown(PresentFrameWrapper(isValidFrame = true, topScreenWidth = 240, oneScreenHeight = 160), 0f, 240f, 0f, 160f)
    }

    private fun window(x: Float, y: Float, width: Float, height: Float) = WideWindow(
        showWidth = 342, frameWidth = 548, x = x, width = width, frameHeight = 288, y = y, height = height, frameOffsetX = 87, frameOffsetY = 48,
    )

    private fun assertShown(frame: PresentFrameWrapper, left: Float, right: Float, top: Float, bottom: Float) {
        assertEquals(listOf(left, right, top, bottom), listOf(frame.shownLeft, frame.shownRight, frame.shownTop, frame.shownBottom))
    }

    // Looking 87 columns right of and 48 rows below the middle at 4x, with a guard band on the left and on top: 2448 x 2056 texels
    private fun lookingFrame(window: WideWindow?) = sweptFrame(548, 48, FrameGuard(64, 0, 32, 0), 87, 48, window, 4)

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
