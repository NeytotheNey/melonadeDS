package me.magnum.melonds.domain.model.layout

import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.camera.CameraScreen
import me.magnum.melonds.domain.model.camera.GbaExpandView
import me.magnum.melonds.domain.model.camera.WideWindow
import me.magnum.melonds.domain.model.render.FrameGuard
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** Rects are the DS top screen's then the bottom's as the renderer gets them, and a 16:9 frame is 342 DS pixels wide. */
class ScreensDrawingTest {

    private val wideFrame = 342
    // Sides of a 342 wide frame's half, as u coordinates: (342 - 256) / 2 / 342
    private val narrowLeftU = 43f / 342f

    private val wideTopSlot = Rect(0, 0, 640, 360)
    private val bottomSlot = Rect(640, 0, 320, 240)
    // The middle 256 of 342 columns of the top slot
    private val wideTopSlotNative = Rect(80, 0, 480, 360)

    @Test
    fun notSwappedTheTopScreenIsWideAndTheBottomOneNarrow() {
        val drawing = getScreensDrawing(wideTopSlot, bottomSlot, wideFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f)

        assertScreen(drawing.topScreen, wideTopSlot, wideTopSlotNative, 0f, 1f)
        assertScreen(drawing.bottomScreen, bottomSlot, bottomSlot, narrowLeftU, 1f - narrowLeftU)
        assertEquals(bottomSlot, drawing.touchScreenRect)
    }

    @Test
    fun notSwappedAStretchedBottomScreenIsUsedAsItIs() {
        // Made 16:9 by the player in the editor
        val stretchedBottomSlot = Rect(640, 0, 320, 180)
        val drawing = getScreensDrawing(wideTopSlot, stretchedBottomSlot, wideFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f)

        assertScreen(drawing.bottomScreen, stretchedBottomSlot, stretchedBottomSlot, narrowLeftU, 1f - narrowLeftU)
        assertEquals(stretchedBottomSlot, drawing.touchScreenRect)
    }

    @Test
    fun swappedTheBottomScreenIsWideAndTouchesGoToItsMiddle() {
        val drawing = getScreensDrawing(bottomSlot, wideTopSlot, wideFrame, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f)

        assertScreen(drawing.bottomScreen, wideTopSlot, wideTopSlotNative, 0f, 1f)
        assertScreen(drawing.topScreen, bottomSlot, bottomSlot, narrowLeftU, 1f - narrowLeftU)
        assertEquals(wideTopSlotNative, drawing.touchScreenRect)
    }

    @Test
    fun swappedInAWideLayoutTheTopScreenKeeps4By3InAStretchedRect() {
        val stretchedBottomSlot = Rect(640, 0, 320, 180)
        val drawing = getScreensDrawing(stretchedBottomSlot, wideTopSlot, wideFrame, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f)

        assertScreen(drawing.topScreen, Rect(680, 0, 240, 180), Rect(680, 0, 240, 180), narrowLeftU, 1f - narrowLeftU)
    }

    @Test
    fun swappedInAWideLayoutTheTopScreenKeeps4By3InATallRect() {
        val tallBottomSlot = Rect(0, 0, 300, 485)
        val drawing = getScreensDrawing(tallBottomSlot, wideTopSlot, wideFrame, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f)

        assertEquals(Rect(0, 130, 300, 225), drawing.topScreen?.drawRect)
    }

    @Test
    fun swappedWithANarrowFrameTheBottomScreenIsFittedAt4By3() {
        // Widescreen off, or a frame from before the width changed
        val drawing = getScreensDrawing(bottomSlot, wideTopSlot, 256, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f)

        assertScreen(drawing.bottomScreen, Rect(80, 0, 480, 360), Rect(80, 0, 480, 360), 0f, 1f)
        assertScreen(drawing.topScreen, bottomSlot, bottomSlot, 0f, 1f)
        assertEquals(Rect(80, 0, 480, 360), drawing.touchScreenRect)
    }

    @Test
    fun swappedInALayoutThatIsNotWideTheBottomScreenGrowsUpToTheOtherScreen() {
        // A 4:3 top slot right beside the bottom slot can't grow sideways, so the wide picture gets shorter instead
        val topSlot = Rect(0, 0, 480, 360)
        val besideSlot = Rect(480, 0, 320, 240)
        val drawing = getScreensDrawing(besideSlot, topSlot, wideFrame, isWideLayout = false, areScreensSwapped = true, surfaceWidth = 1000f)

        assertScreen(drawing.bottomScreen, Rect(0, 46, 480, 269), Rect(60, 46, 360, 269), 0f, 1f)
        assertScreen(drawing.topScreen, besideSlot, besideSlot, narrowLeftU, 1f - narrowLeftU)
        assertEquals(Rect(60, 46, 360, 269), drawing.touchScreenRect)
    }

    @Test
    fun missingScreensAreLeftOut() {
        // A screen on an external display, say
        val drawing = getScreensDrawing(null, wideTopSlot, wideFrame, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f)

        assertNull(drawing.topScreen)
        assertEquals(wideTopSlotNative, drawing.touchScreenRect)
        assertNull(getScreensDrawing(wideTopSlot, null, wideFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f).touchScreenRect)
    }

    // The camera: 16:9 shown from a 512 wide frame
    private val cameraFrame = 512
    private val cameraCentered = WideWindow.centered(342, cameraFrame)

    @Test
    fun aCenteredCameraWindowLooksLikeAFrameAtTheShowWidth() {
        val drawing = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = cameraCentered)

        assertScreen(drawing.topScreen, wideTopSlot, wideTopSlotNative, 85f / 512f, 427f / 512f)
        // The bottom screen is still the frame's middle 256
        assertScreen(drawing.bottomScreen, bottomSlot, bottomSlot, 0.25f, 0.75f)
        val overlay = drawing.topScreen!!.overlay
        assertEquals(0f, overlay.leftU, 0.0001f)
        assertEquals(1f, overlay.rightU, 0.0001f)
        assertEquals(80.47f, overlay.left, 0.01f)
    }

    @Test
    fun aZoomedOutWindowIsLetterboxed() {
        val window = WideWindow(342, cameraFrame, 0f, 512f)
        val drawing = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = window)

        // 360 * 342 / 512 tall, with the middle 256 of 512 columns in the middle half
        assertScreen(drawing.topScreen, Rect(0, 60, 640, 240), Rect(160, 60, 320, 240), 0f, 1f)
        // The output cap still sizes the frame for 1x, so zooming doesn't change the internal scale
        assertEquals(wideTopSlotNative, drawing.topScreen!!.nativeRectAt1x)
        // Without a margin it's all 192 rows
        assertRows(drawing.topScreen, 0f, 192f)
    }

    // Stage 2: 48 rows of margin above and below, so the top screen's half is 288 rows
    private val tallCentered = WideWindow.centered(342, cameraFrame, 288)

    @Test
    fun aZoomedOutWindowWithAMarginFillsTheScreen() {
        val height = 192f * 512f / 342f
        val window = WideWindow(342, cameraFrame, 0f, 512f, 288, (288f - height) / 2f, height)
        val drawing = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = window)

        // The whole rect, with the middle 256 of 512 columns and 192 of the window's 287.4 rows in the middle
        assertScreen(drawing.topScreen, wideTopSlot, Rect(160, 60, 320, 240), 0f, 1f)
        assertRows(drawing.topScreen, (288f - height) / 2f, (288f + height) / 2f)
        val overlay = drawing.topScreen!!.overlay
        assertEquals(59.77f, overlay.top, 0.01f)
        assertEquals(300.23f, overlay.bottom, 0.01f)
        assertEquals(0f, overlay.topV, 0.0001f)
        assertEquals(1f, overlay.bottomV, 0.0001f)
        assertEquals(wideTopSlotNative, drawing.topScreen.nativeRectAt1x)
    }

    @Test
    fun atOneXWithAMarginItsTheSameRectsShowingTheMiddleRows() {
        val withMargin = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = tallCentered, frameMargin = 48)
        val without = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = cameraCentered)

        assertScreen(withMargin.topScreen, wideTopSlot, wideTopSlotNative, 85f / 512f, 427f / 512f)
        assertRows(withMargin.topScreen, 48f, 240f)
        assertEquals(without.topScreen!!.overlay, withMargin.topScreen!!.overlay)
        assertEquals(without.bottomScreen, withMargin.bottomScreen)
        assertRows(withMargin.bottomScreen, 0f, 192f)
    }

    @Test
    fun aWindowPannedUpCutsTheDrawingsAtThePicturesBottom() {
        val window = WideWindow(342, cameraFrame, 85f, 342f, 288, 0f, 192f)
        val drawing = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = window)

        // The top 48 rows are margin, so DS line 0 is a quarter of the way down and the screen runs past the picture
        assertScreen(drawing.topScreen, wideTopSlot, Rect(80, 90, 480, 360), 85f / 512f, 427f / 512f)
        assertRows(drawing.topScreen, 0f, 192f)
        val overlay = drawing.topScreen!!.overlay
        assertEquals(90f, overlay.top, 0.01f)
        assertEquals(360f, overlay.bottom, 0.01f)
        assertEquals(0f, overlay.topV, 0.0001f)
        assertEquals(0.75f, overlay.bottomV, 0.0001f)
    }

    @Test
    fun withoutAWindowTheMarginIsLeftOut() {
        val drawing = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, frameMargin = 48)
        val without = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f)

        assertRows(drawing.topScreen, 48f, 240f)
        assertRows(drawing.bottomScreen, 0f, 192f)
        assertEquals(without.topScreen!!.drawRect, drawing.topScreen!!.drawRect)
        assertRows(without.topScreen, 0f, 192f)

        // Swapped, the DS top screen is the narrow one and still shows its middle rows
        val swapped = getScreensDrawing(bottomSlot, wideTopSlot, cameraFrame, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f, frameMargin = 48)
        assertRows(swapped.topScreen, 48f, 240f)
        assertRows(swapped.bottomScreen, 0f, 192f)
    }

    @Test
    fun swappedTheWindowLeavesTheBottomScreensRowsAlone() {
        val drawing = getScreensDrawing(bottomSlot, wideTopSlot, cameraFrame, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f, wideWindow = tallCentered, frameMargin = 48)

        assertEquals(wideTopSlotNative, drawing.touchScreenRect)
        assertRows(drawing.bottomScreen, 0f, 192f)
        assertRows(drawing.topScreen, 48f, 240f)
    }

    @Test
    fun aPannedWindowCutsTheDrawingsToThePicture() {
        val window = WideWindow(342, cameraFrame, 0f, 342f)
        val drawing = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = window)

        val overlay = drawing.topScreen!!.overlay
        assertEquals(640f, overlay.right, 0.01f)
        assertEquals(0f, overlay.leftU, 0.0001f)
        // Columns 128 to 341 of the frame are the middle 256's first 214
        assertEquals(214f / 256f, overlay.rightU, 0.0001f)
        assertEquals(0f, drawing.topScreen.leftU, 0.0001f)
        assertEquals(342f / 512f, drawing.topScreen.rightU, 0.0001f)
    }

    @Test
    fun swappedTouchesFollowTheCenteredWindow() {
        val drawing = getScreensDrawing(bottomSlot, wideTopSlot, cameraFrame, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f, wideWindow = cameraCentered)

        assertEquals(wideTopSlotNative, drawing.touchScreenRect)
    }

    @Test
    fun aWindowForAnotherFrameWidthIsLeftOut() {
        val withWindow = getScreensDrawing(wideTopSlot, bottomSlot, wideFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = cameraCentered)
        val without = getScreensDrawing(wideTopSlot, bottomSlot, wideFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f)

        assertEquals(without, withWindow)
    }

    // The sun's guard band: 64 DS pixels on each side and 64 rows above and below, which are never shown
    private val guard = 64
    private val allSides = FrameGuard.all(guard)

    @Test
    fun aGuardOf0ChangesNothing() {
        val plain = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = tallCentered, frameMargin = 48)
        val guarded = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = tallCentered, frameMargin = 48, frameGuard = FrameGuard.NONE)

        assertEquals(plain, guarded)
    }

    @Test
    fun aGuardAt256ShownIsCutOffAndTheScreensLandAsWithout() {
        val topSlot = Rect(0, 0, 640, 480)
        val plain = getScreensDrawing(topSlot, bottomSlot, 256, isWideLayout = false, areScreensSwapped = false, surfaceWidth = 960f)
        // WideMelon off: 256 + 2 * 64 columns and 64 margin rows, all of them guard
        val guarded = getScreensDrawing(topSlot, bottomSlot, 384, isWideLayout = false, areScreensSwapped = false, surfaceWidth = 960f, frameMargin = guard, frameGuard = allSides)

        assertScreen(guarded.topScreen, topSlot, topSlot, 64f / 384f, 320f / 384f)
        assertRows(guarded.topScreen, 64f, 256f)
        assertScreen(guarded.bottomScreen, bottomSlot, bottomSlot, 64f / 384f, 320f / 384f)
        assertRows(guarded.bottomScreen, 0f, 192f)
        assertSamePlaces(plain, guarded)
    }

    @Test
    fun aGuardAt342ShownIsCutOffAndTheScreensLandAsWithout() {
        val plain = getScreensDrawing(wideTopSlot, bottomSlot, wideFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f)
        val guarded = getScreensDrawing(wideTopSlot, bottomSlot, 470, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, frameMargin = guard, frameGuard = allSides)

        // The shown 342 columns are 64 to 406 of 470, and the bottom screen is still the middle 256
        assertScreen(guarded.topScreen, wideTopSlot, wideTopSlotNative, 64f / 470f, 406f / 470f)
        assertRows(guarded.topScreen, 64f, 256f)
        assertScreen(guarded.bottomScreen, bottomSlot, bottomSlot, 107f / 470f, 363f / 470f)
        assertSamePlaces(plain, guarded)
        // The output cap sizes the frame for the shown screen, not the guard
        assertEquals(plain.topScreen!!.nativeRectAt1x, guarded.topScreen!!.nativeRectAt1x)
    }

    @Test
    fun swappedAGuardIsCutOffBothScreens() {
        val plain = getScreensDrawing(bottomSlot, wideTopSlot, wideFrame, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f)
        val guarded = getScreensDrawing(bottomSlot, wideTopSlot, 470, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f, frameMargin = guard, frameGuard = allSides)

        // The wide DS bottom screen shows the shown 342 columns and its own rows, the narrow DS top screen the middle 256 and its 192 rows
        assertScreen(guarded.bottomScreen, wideTopSlot, wideTopSlotNative, 64f / 470f, 406f / 470f)
        assertRows(guarded.bottomScreen, 0f, 192f)
        assertScreen(guarded.topScreen, bottomSlot, bottomSlot, 107f / 470f, 363f / 470f)
        assertRows(guarded.topScreen, 64f, 256f)
        assertEquals(wideTopSlotNative, guarded.touchScreenRect)
        assertSamePlaces(plain, guarded)
    }

    @Test
    fun aZoomedOutWindowWithAGuardShowsTheWholeShownFrameAndNoneOfTheGuard() {
        // The camera's shown frame is 512 wide with 48 margin rows; the guard makes it 640 wide with 112
        val height = 192f * 512f / 342f
        val window = WideWindow(342, cameraFrame, 0f, 512f, 288, (288f - height) / 2f, height)
        val plain = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = window, frameMargin = 48)
        val guarded = getScreensDrawing(wideTopSlot, bottomSlot, 640, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = window, frameMargin = 112, frameGuard = allSides)

        assertScreen(guarded.topScreen, wideTopSlot, Rect(160, 60, 320, 240), 64f / 640f, 576f / 640f)
        assertRows(guarded.topScreen, 64f + (288f - height) / 2f, 64f + (288f + height) / 2f)
        assertScreen(guarded.bottomScreen, bottomSlot, bottomSlot, 192f / 640f, 448f / 640f)
        assertSamePlaces(plain, guarded)
    }

    @Test
    fun aWindowPannedToTheLimitsWithAGuardStopsAtTheGuard() {
        // Panned all the way left and up at 1x, and all the way right and down
        val topLeft = WideWindow(342, cameraFrame, 0f, 342f, 288, 0f, 192f)
        val bottomRight = WideWindow(342, cameraFrame, 170f, 342f, 288, 96f, 192f)
        val atTopLeft = getScreensDrawing(wideTopSlot, bottomSlot, 640, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = topLeft, frameMargin = 112, frameGuard = allSides)
        val atBottomRight = getScreensDrawing(wideTopSlot, bottomSlot, 640, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = bottomRight, frameMargin = 112, frameGuard = allSides)

        assertEquals(64f / 640f, atTopLeft.topScreen!!.leftU, 0.0001f)
        assertEquals(406f / 640f, atTopLeft.topScreen.rightU, 0.0001f)
        assertRows(atTopLeft.topScreen, 64f, 256f)
        assertEquals(234f / 640f, atBottomRight.topScreen!!.leftU, 0.0001f)
        assertEquals(576f / 640f, atBottomRight.topScreen.rightU, 0.0001f)
        assertRows(atBottomRight.topScreen, 160f, 352f)
        val plain = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = bottomRight, frameMargin = 48)
        assertSamePlaces(plain, atBottomRight)
    }

    @Test
    fun aGuardTooBigForTheFrameIsKeptToIt() {
        // 300 columns leave room for 22 on each side, and the 10 margin rows for 10 of them
        val drawing = getScreensDrawing(wideTopSlot, bottomSlot, 300, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, frameMargin = 10, frameGuard = allSides)

        assertEquals(10f / 300f, drawing.topScreen!!.leftU, 0.0001f)
        assertEquals(290f / 300f, drawing.topScreen.rightU, 0.0001f)
        assertRows(drawing.topScreen, 10f, 202f)
    }

    // A DS frame drawn off center for the camera: 504 columns and 288 rows, its middle 124 columns right of and 48 rows below the DS screen's

    @Test
    fun aFrameDrawnOffCenterShowsTheWindowAndTheNarrowScreensOwnColumns() {
        // Panned all the way right and down at 1x
        val window = WideWindow(342, 504, 162f, 342f, 288, 96f, 192f, frameOffsetX = 124, frameOffsetY = 48)
        val drawing = getScreensDrawing(wideTopSlot, bottomSlot, 504, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = window, frameMargin = 48)

        assertEquals(162f / 504f, drawing.topScreen!!.leftU, 0.0001f)
        assertEquals(1f, drawing.topScreen.rightU, 0.0001f)
        assertRows(drawing.topScreen, 96f, 288f)
        // The DS screen starts at the frame's first column
        assertScreen(drawing.bottomScreen, bottomSlot, bottomSlot, 0f, 256f / 504f)
        assertRows(drawing.bottomScreen, 0f, 192f)
        assertEquals(bottomSlot, drawing.touchScreenRect)

        // The same picture and places as from a centered frame that reaches as far
        val centered = WideWindow(342, 752, 410f, 342f, 384, 192f, 192f)
        val wide = getScreensDrawing(wideTopSlot, bottomSlot, 752, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = centered, frameMargin = 96)
        assertSamePlaces(wide, drawing)
    }

    // The guard band on some sides only, the ones the sun's march can leave the screen through: 64 columns and rows on each of those

    @Test
    fun aLeftAndTopGuardAt342IsCutOffAndTheBottomScreenSitsUnderTheNativeColumns() {
        val plain = getScreensDrawing(wideTopSlot, bottomSlot, wideFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f)
        // 342 + 64 columns, and 32 margin rows that are all the top guard's
        val guarded = getScreensDrawing(
            wideTopSlot, bottomSlot, 406, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, frameMargin = 32,
            frameGuard = FrameGuard(left = 64, top = 64),
        )

        // The shown 342 columns are 64 to 406 of 406, and the native 256 (the bottom screen's too) 107 to 363
        assertScreen(guarded.topScreen, wideTopSlot, wideTopSlotNative, 64f / 406f, 1f)
        assertRows(guarded.topScreen, 64f, 256f)
        assertScreen(guarded.bottomScreen, bottomSlot, bottomSlot, 107f / 406f, 363f / 406f)
        assertRows(guarded.bottomScreen, 0f, 192f)
        assertSamePlaces(plain, guarded)
        assertEquals(plain.topScreen!!.nativeRectAt1x, guarded.topScreen!!.nativeRectAt1x)
    }

    @Test
    fun aRightAndBottomGuardAt256ShownIsCutOff() {
        val topSlot = Rect(0, 0, 640, 480)
        val plain = getScreensDrawing(topSlot, bottomSlot, 256, isWideLayout = false, areScreensSwapped = false, surfaceWidth = 960f)
        val guarded = getScreensDrawing(
            topSlot, bottomSlot, 320, isWideLayout = false, areScreensSwapped = false, surfaceWidth = 960f, frameMargin = 32,
            frameGuard = FrameGuard(right = 64, bottom = 64),
        )

        assertScreen(guarded.topScreen, topSlot, topSlot, 0f, 256f / 320f)
        assertRows(guarded.topScreen, 0f, 192f)
        assertScreen(guarded.bottomScreen, bottomSlot, bottomSlot, 0f, 256f / 320f)
        assertSamePlaces(plain, guarded)
    }

    @Test
    fun swappedALeftAndTopGuardIsCutOffBothScreens() {
        val plain = getScreensDrawing(bottomSlot, wideTopSlot, wideFrame, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f)
        val guarded = getScreensDrawing(
            bottomSlot, wideTopSlot, 406, isWideLayout = true, areScreensSwapped = true, surfaceWidth = 960f, frameMargin = 32,
            frameGuard = FrameGuard(left = 64, top = 64),
        )

        // The wide DS bottom screen shows the shown 342 columns and its own rows, the narrow DS top screen the native 256 and its 192 rows
        assertScreen(guarded.bottomScreen, wideTopSlot, wideTopSlotNative, 64f / 406f, 1f)
        assertRows(guarded.bottomScreen, 0f, 192f)
        assertScreen(guarded.topScreen, bottomSlot, bottomSlot, 107f / 406f, 363f / 406f)
        assertRows(guarded.topScreen, 64f, 256f)
        assertEquals(wideTopSlotNative, guarded.touchScreenRect)
        assertSamePlaces(plain, guarded)
    }

    @Test
    fun aZoomedOutWindowWithALeftAndBottomGuardShowsTheWholeShownFrameAndNoneOfTheGuard() {
        // The camera's shown frame is 512 wide with 48 margin rows; the guard makes it 576 wide with 80
        val height = 192f * 512f / 342f
        val window = WideWindow(342, cameraFrame, 0f, 512f, 288, (288f - height) / 2f, height)
        val plain = getScreensDrawing(wideTopSlot, bottomSlot, cameraFrame, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = window, frameMargin = 48)
        val guarded = getScreensDrawing(
            wideTopSlot, bottomSlot, 576, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, wideWindow = window, frameMargin = 80,
            frameGuard = FrameGuard(left = 64, bottom = 64),
        )

        assertScreen(guarded.topScreen, wideTopSlot, Rect(160, 60, 320, 240), 64f / 576f, 1f)
        assertRows(guarded.topScreen, (288f - height) / 2f, (288f + height) / 2f)
        assertScreen(guarded.bottomScreen, bottomSlot, bottomSlot, 192f / 576f, 448f / 576f)
        assertSamePlaces(plain, guarded)
    }

    @Test
    fun aOneSidedGuardTooBigForTheFrameIsKeptToItsAxis() {
        // 300 columns leave room for 44 on one side, and the 10 margin rows for 20 rows above
        val drawing = getScreensDrawing(
            wideTopSlot, bottomSlot, 300, isWideLayout = true, areScreensSwapped = false, surfaceWidth = 960f, frameMargin = 10,
            frameGuard = FrameGuard(left = 64, top = 64),
        )

        assertEquals(44f / 300f, drawing.topScreen!!.leftU, 0.0001f)
        assertEquals(1f, drawing.topScreen.rightU, 0.0001f)
        assertRows(drawing.topScreen, 20f, 212f)
    }

    @Test
    fun aOneScreenFrameFillsA3By2TopScreenWithAllOfItsTexture() {
        val slot = Rect(0, 0, 480, 320)
        val drawing = getOneScreenDrawing(slot, 240, 160)

        assertScreen(drawing.topScreen, slot, slot, 0f, 1f)
        assertRows(drawing.topScreen, 0f, 160f)
        assertNull(drawing.bottomScreen)
        assertNull(drawing.touchScreenRect)
    }

    @Test
    fun aOneScreenFrameKeeps3By2InA4By3TopScreen() {
        // 640 wide makes 426.7 rows, centered in the 480
        val drawing = getOneScreenDrawing(Rect(0, 0, 640, 480), 240, 160)

        assertScreen(drawing.topScreen, Rect(0, 27, 640, 426), Rect(0, 27, 640, 426), 0f, 1f)
        assertRows(drawing.topScreen, 0f, 160f)
    }

    @Test
    fun aGbaFrameShowsTheFirst240By160DsPixelsOfTheLuaDrawingsOverTheFrame() {
        val drawing = getOneScreenDrawing(Rect(0, 0, 640, 480), 240, 160)

        val overlay = drawing.topScreen!!.overlay
        assertEquals(OverlayDrawing(drawing.topScreen!!.drawRect), overlay.copy(rightU = 1f, bottomV = 1f))
        assertEquals(240f / 256f, overlay.rightU)
        assertEquals(160f / 192f, overlay.bottomV)
        assertEquals(0f, overlay.leftU)
        assertEquals(0f, overlay.topV)
    }

    @Test
    fun aOneScreenFrameIsNotShownWithoutATopScreen() {
        val drawing = getOneScreenDrawing(null, 240, 160)

        assertNull(drawing.topScreen)
        assertNull(drawing.bottomScreen)
    }

    @Test
    fun anExpandedFrameFillsABoxOfItsShape() {
        // 284x160 in 1920x1080: 1.775 against 1.778
        val wideBox = Rect(0, 0, 1920, 1080)
        val wide = getOneScreenDrawing(wideBox, 284, 160).topScreen!!
        assertEquals(wideBox, wide.drawRect)
        assertEquals(Rect(149, 0, 1622, 1080), wide.nativeRect)
        assertRows(wide, 0f, 160f)

        val tallBox = Rect(0, 100, 1080, 1920)
        val tall = getOneScreenDrawing(tallBox, 240, 160, frameMargin = 133).topScreen!!
        assertEquals(tallBox, tall.drawRect)
        assertEquals(Rect(0, 699, 1080, 722), tall.nativeRect)
        assertRows(tall, 0f, 426f)
    }

    @Test
    fun anExpandedFrameFromBeforeALayoutChangeKeepsItsShape() {
        val drawing = getOneScreenDrawing(Rect(0, 0, 1080, 1920), 284, 160).topScreen!!

        assertEquals(Rect(0, 656, 1080, 608), drawing.drawRect)
    }

    @Test
    fun anExpandedFramesLuaDrawingsStayOnTheGamesOwnScreen() {
        val drawing = getOneScreenDrawing(Rect(0, 0, 1920, 1080), 284, 160).topScreen!!

        assertEquals(OverlayDrawing(drawing.nativeRect).copy(rightU = 240f / 256f, bottomV = 160f / 192f), drawing.overlay)
    }

    @Test
    fun theCameraShowsItsWindowOfAnExpandedFrame() {
        val box = Rect(0, 0, 1136, 640)
        val window = WideWindow.centered(284, 568, 320, 160, CameraScreen.GBA)
        val drawing = getOneScreenDrawing(box, 568, 160, 80, window).topScreen!!

        assertScreen(drawing, box, Rect(88, 0, 960, 640), 142f / 568f, 426f / 568f)
        assertEquals(Rect(88, 0, 960, 640), drawing.nativeRectAt1x)
        assertRows(drawing, 80f, 240f)
    }

    @Test
    fun aTallViewsCameraHasTheGamesScreenInTheMiddle() {
        val window = WideWindow.centered(240, 360, 640, 426, CameraScreen.GBA)
        val drawing = getOneScreenDrawing(Rect(0, 0, 480, 852), 360, 160, 240, window).topScreen!!

        assertEquals(Rect(0, 266, 480, 320), drawing.nativeRect)
        assertEquals(Rect(0, 266, 480, 320), drawing.nativeRectAt1x)
    }

    @Test
    fun aZoomedInWindowCutsTheLuaDrawingsAtThePicturesEdge() {
        // Panned right by 40 columns: the first 18 of the game's 240 are past the left edge
        val window = WideWindow(284, 568, 182f, 284f, 320, 80f, 160f, 160, CameraScreen.GBA)
        val overlay = getOneScreenDrawing(Rect(0, 0, 1136, 640), 568, 160, 80, window).topScreen!!.overlay

        assertEquals(0f, overlay.left, 0.001f)
        assertEquals(18f / 256f, overlay.leftU, 0.0001f)
        assertEquals(240f / 256f, overlay.rightU, 0.0001f)
    }

    @Test
    fun anExpandedPictureFillsABoxOfAnyShape() {
        for (width in 300..2700 step 7) {
            for (height in 200..2700 step 11) {
                // Past these shapes the core's largest view leaves bars
                if (width * 160 > height * 768 || height * 240 > width * 640) continue
                val box = Rect(0, 0, width, height)
                val view = GbaExpandView.forBox(width, height)
                val drawing = getOneScreenDrawing(box, view.showWidth, 160, view.getArea(1f).rows).topScreen!!
                // A 3:2 box to the pixel has the plain picture, as without EXPAND
                val missing = if (view == GbaExpandView()) 1 else 0
                assertTrue("$box has $view at ${drawing.drawRect}", width - drawing.drawRect.width <= missing && height - drawing.drawRect.height <= missing)
            }
        }
    }

    @Test
    fun theLuaDrawingsMoveOutOfTheViewWithTheGamesOwnScreen() {
        val box = Rect(0, 0, 1136, 640)
        // 142 columns right and 80 rows down: the screen's lower right part is left at the top left
        val window = WideWindow(284, 286, 1f, 284f, 162, 1f, 160f, 160, CameraScreen.GBA, 142, 80)
        val drawing = getOneScreenDrawing(box, 286, 160, 1, window).topScreen!!
        assertEquals(Rect(-480, -320, 960, 640), drawing.nativeRect)
        assertEquals(Rect(88, 0, 960, 640), drawing.nativeRectAt1x)
        assertEquals(OverlayDrawing(0f, 0f, 480f, 320f, 120f / 256f, 240f / 256f, 80f / 192f, 160f / 192f), drawing.overlay)

        // A whole view away nothing of it shows
        val away = getOneScreenDrawing(box, 286, 160, 1, window.copy(frameOffsetX = 284)).topScreen!!.overlay
        assertEquals(away.left, away.right, 0f)
    }

    // The same places on the surface: rects and Lua drawings
    private fun assertSamePlaces(expected: ScreensDrawing, actual: ScreensDrawing) {
        listOf(expected.topScreen to actual.topScreen, expected.bottomScreen to actual.bottomScreen).forEach { (want, got) ->
            assertEquals(want!!.drawRect, got!!.drawRect)
            assertEquals(want.nativeRect, got.nativeRect)
            assertEquals(want.nativeRectAt1x, got.nativeRectAt1x)
            assertEquals(want.overlay, got.overlay)
        }
    }

    private fun assertRows(screen: ScreenDrawing?, topRow: Float, bottomRow: Float) {
        assertEquals(topRow, screen!!.topRow, 0.001f)
        assertEquals(bottomRow, screen.bottomRow, 0.001f)
    }

    private fun assertScreen(screen: ScreenDrawing?, drawRect: Rect, nativeRect: Rect, leftU: Float, rightU: Float) {
        assertEquals(drawRect, screen?.drawRect)
        assertEquals(nativeRect, screen?.nativeRect)
        assertEquals(leftU, screen!!.leftU, 0.0001f)
        assertEquals(rightU, screen.rightU, 0.0001f)
    }
}
