package me.magnum.melonds.domain.model.camera

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The same cases and numbers as the desktop's GbaExpandTests.cpp. */
class GbaExpandViewTest {

    private val frameSeconds = 1f / 60f

    @Test
    fun aWiderBoxAddsColumnsAndATallerOneRows() {
        assertEquals(GbaExpandView(240, 160), GbaExpandView.forBox(960, 640))
        assertEquals(GbaExpandView(284, 160), GbaExpandView.forBox(1920, 1080))
        assertEquals(GbaExpandView(344, 160), GbaExpandView.forBox(3440, 1600))
        assertEquals(GbaExpandView(568, 160), GbaExpandView.forBox(1136, 320))
        assertEquals(GbaExpandView(240, 180), GbaExpandView.forBox(1600, 1200))
        assertEquals(GbaExpandView(240, 426), GbaExpandView.forBox(1080, 1920))
    }

    @Test
    fun theViewStopsAtWhatTheCoreDraws() {
        assertEquals(GbaExpandView(768, 160), GbaExpandView.forBox(10000, 100))
        assertEquals(GbaExpandView(240, 640), GbaExpandView.forBox(100, 10000))
        // A box with no size yet
        assertEquals(GbaExpandView(240, 160), GbaExpandView.forBox(0, 0))
    }

    @Test
    fun aThreeByTwoBoxHasNoMargins() {
        // The built-in layouts' screens, which are 3:2 to the nearest pixel
        listOf(411 to 274, 1155 to 770, 1534 to 1022, 1276 to 850).forEach { (width, height) ->
            assertEquals(GbaExpandMargins(0, 0), GbaExpandView.forBox(width, height).getMargins(1f))
        }
    }

    @Test
    fun theWidestViewIsTwiceTheShownOneOrTheCoresLimit() {
        assertEquals(568, GbaExpandView(284, 160).maxWidth)
        assertEquals(480, GbaExpandView(240, 160).maxWidth)
        assertEquals(768, GbaExpandView(568, 160).maxWidth)
        // 640 rows are 1.5 times the 426
        assertEquals(360, GbaExpandView(240, 426).maxWidth)
        // No room left, so no camera
        assertEquals(768, GbaExpandView(768, 160).maxWidth)
    }

    @Test
    fun theMarginsHoldTheViewAtEachZoom() {
        assertEquals(GbaExpandMargins(22, 0), GbaExpandView(284, 160).getMargins(1f))
        assertEquals(GbaExpandMargins(58, 20), GbaExpandView(284, 160).getMargins(1.25f))
        assertEquals(GbaExpandMargins(164, 80), GbaExpandView(284, 160).getMargins(2f))
        assertEquals(GbaExpandMargins(0, 133), GbaExpandView(240, 426).getMargins(1f))
        // Never past the core's largest view
        assertEquals(264, GbaExpandView(568, 160).getMargins(3f).side)
        assertEquals(240, GbaExpandView(240, 426).getMargins(3f).rows)
    }

    @Test
    fun aPinchedZoomIsDrawnForTheNextStepUpToTheWidest() {
        val view = GbaExpandView(284, 160)

        assertEquals(view.getMargins(1.25f), view.getCameraMargins(1.1f))
        assertEquals(view.getMargins(2f), view.getCameraMargins(5f))
        assertEquals(view.getMargins(1f), view.getCameraMargins(1f))
    }

    private fun cameraFor(view: GbaExpandView) = WideCamera().apply {
        screen = CameraScreen.GBA
        showHeight = view.showHeight
    }

    // A frame of the view as the core draws it for the zoom, which has no wing lines
    private fun frameFor(view: GbaExpandView, zoom: Float, scene: Int): WideCameraFrame {
        val margins = view.getMargins(zoom)
        return WideCameraFrame(view.showWidth, 240 + 2 * margins.side, topWingLines = 0, areScreensSwapped = false, margins.rows, scene, view.maxWidth)
    }

    private fun WideCamera.play(frame: WideCameraFrame, seconds: Float, input: WideCameraInput = WideCameraInput()): WideWindow? {
        var window: WideWindow? = null
        repeat((seconds / frameSeconds).toInt()) { window = update(frame, input, WideCameraRequest.NONE, frameSeconds) }
        return window
    }

    @Test
    fun theFieldShowsThePlayersZoomAndATextBoxPullsIn() {
        val view = GbaExpandView(284, 160)
        val camera = cameraFor(view).apply { setPlayerZoom(1.5f) }

        val field = camera.play(frameFor(view, 2f, GameScene.FIELD), 2f)!!
        assertEquals(426f, field.width, 0.01f)
        assertEquals(240f, field.height, 0.01f)
        assertEquals(0f, field.offset, 0.01f)
        assertEquals(0f, field.offsetY, 0.01f)
        assertEquals(80, field.margin)

        val text = camera.play(frameFor(view, 2f, GameScene.TEXT), 2f)!!
        assertEquals(284f, text.width, 0.01f)
        assertEquals(160f, text.height, 0.01f)
    }

    @Test
    fun aTallViewShowsItsOwnRowsAt1xAndMoreZoomedOut() {
        val view = GbaExpandView(240, 426)
        val camera = cameraFor(view)

        val native = camera.play(frameFor(view, 1.5f, GameScene.FIELD), 2f)!!
        assertEquals(240f, native.width, 0.01f)
        assertEquals(426f, native.height, 0.01f)

        camera.setPlayerZoom(1.25f)
        val zoomedOut = camera.play(frameFor(view, 1.5f, GameScene.FIELD), 2f)!!
        assertEquals(300f, zoomedOut.width, 0.01f)
        assertEquals(532.5f, zoomedOut.height, 0.01f)
    }

    @Test
    fun theStickStopsAtTheFramesEdges() {
        val view = GbaExpandView(284, 160)
        val window = cameraFor(view).play(frameFor(view, 2f, GameScene.FIELD), 5f, WideCameraInput(stickX = 1f, stickY = 1f))!!

        assertTrue(window.offset > 0f && window.x + window.width <= window.frameWidth)
        assertTrue(window.offsetY > 0f && window.y + window.height <= window.frameHeight)
    }

    @Test
    fun aFrameNoWiderThanTheViewHasNoWindow() {
        val view = GbaExpandView(240, 160)

        assertNull(cameraFor(view).play(frameFor(view, 1f, GameScene.FIELD), 1f))
        assertEquals(false, WideWindow.centered(240, 240, 160, 160, CameraScreen.GBA).fits(240))
        val window = WideWindow.centered(240, 300, 200, 160, CameraScreen.GBA)
        assertEquals(true, window.fits(300))
        // A frame from before the view
        assertEquals(false, window.fits(240))
    }
}
