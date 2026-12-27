package me.magnum.melonds.ui.emulator.camera

import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.MAX_EXPAND_BORDER
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.camera.CameraScreen
import me.magnum.melonds.domain.model.camera.GameScene
import me.magnum.melonds.domain.model.camera.GbaExpandArea
import me.magnum.melonds.domain.model.camera.GbaExpandAreaPlanner
import me.magnum.melonds.domain.model.camera.GbaExpandView
import me.magnum.melonds.domain.model.camera.WideCamera
import me.magnum.melonds.domain.model.camera.WideCameraFrame
import me.magnum.melonds.domain.model.camera.WideCameraInput
import me.magnum.melonds.domain.model.camera.WideCameraRequest
import me.magnum.melonds.domain.model.camera.WideWindow
import me.magnum.melonds.domain.model.layout.getOneScreenDrawing
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The camera of a GBA game with EXPAND, whose core draws what the camera asks for a few frames later. */
class GbaLookAroundTest {
    private val wide = GbaExpandView(284, 160)

    // Shows what the camera asked for LATENCY presented frames ago, as the frame queue at 60 frames a second
    private class LateCore(view: GbaExpandView, startZoom: Float) {
        var scene = GameScene.FIELD
        var asked = view.getArea(startZoom)
        var shown = asked
        val camera = WideCameraController(onCameraChanged = { _, _, _ -> }, gameScene = { scene }, onGbaAreaNeeded = { asked = it })
        private val queue = ArrayDeque(List(LATENCY) { asked })
        private var now = 1L

        init {
            val settings = WideCameraSettings(view.showWidth, returnsToCenter = true, maxWidth = view.maxWidth, showHeight = view.showHeight, screen = CameraScreen.GBA)
            camera.setSettings(settings, startZoom)
        }

        fun present(): WideWindow? {
            shown = queue.removeFirst()
            now += 16_666_667L
            val window = camera.onFrame(now, 240 + 2 * shown.side, shown.rows, 0, frameOffsetX = shown.offsetX, frameOffsetY = shown.offsetY)
            queue.addLast(asked)
            return window
        }

        fun present(seconds: Float): WideWindow? = (1..(seconds * 60).toInt()).map { present() }.last()
    }

    private fun assertAt(x: Float, y: Float, window: WideWindow?) {
        assertNotNull(window)
        assertEquals(x, window!!.offset, 0.01f)
        assertEquals(y, window.offsetY, 0.01f)
    }

    @Test
    fun theViewMovesByAWholeViewEachWayAtEachZoom() {
        listOf(1f, 1.25f, 2f).forEach { zoom ->
            val core = LateCore(wide, zoom)
            core.present(2f)
            core.camera.onSticks(1f, -1f, false)
            assertAt(284f * zoom, -160f * zoom, core.present(4f))
            core.camera.onSticks(-1f, 1f, false)
            assertAt(-284f * zoom, 160f * zoom, core.present(8f))
        }
    }

    @Test
    fun aTallViewAndOneWithNoRoomToZoomOutMoveToo() {
        val tall = LateCore(GbaExpandView(240, 426), 1f)
        tall.present(2f)
        tall.camera.onSticks(1f, 1f, false)
        assertAt(240f, 426f, tall.present(4f))

        val widest = LateCore(GbaExpandView(768, 160), 1f)
        assertNull(widest.present(2f))
        widest.camera.onSticks(1f, 0f, false)
        assertAt(768f, 0f, widest.present(4f))
    }

    @Test
    fun aZoomPressWithNoRoomToZoomOutPicksNothing() {
        val picks = mutableListOf<Float>()
        val camera = WideCameraController(onZoomPicked = { _, zoom -> picks += zoom }, onCameraChanged = { _, _, _ -> }, gameScene = { GameScene.FIELD })
        camera.setSettings(WideCameraSettings(768, returnsToCenter = true, maxWidth = 768, showHeight = 160, screen = CameraScreen.GBA), newStartZoom = 2f)
        camera.onZoomPress()
        camera.onFrame(1L, 768, 0, 0)

        assertEquals(emptyList<Float>(), picks)
    }

    @Test
    fun theBorderKeepsUpWithTheStickAtFullSpeed() {
        listOf(1f, 2f).forEach { zoom ->
            val core = LateCore(wide, zoom)
            core.present(2f)
            core.camera.onSticks(1f, 0f, false)
            core.present(0.5f)
            var last = core.present()!!.offset
            assertEquals(wide.getArea(zoom).side + MAX_EXPAND_BORDER, core.shown.side)
            repeat(20) {
                val window = core.present()!!
                // 5 pixels each frame, never held back by the drawn frame's edge
                assertEquals(WideCamera.PAN_SPEED / 60f, window.offset - last, 0.02f)
                assertTrue(window.x + window.width < window.frameWidth)
                last = window.offset
            }
        }
    }

    @Test
    fun aMoveFasterThanTheBorderStopsAtTheDrawnEdge() {
        val core = LateCore(wide, 1f)
        core.present(2f)
        core.camera.setTouching(true)
        var last = 0f
        repeat(20) {
            core.camera.onTouchMove(-0.1f, 1f, -0.05f)
            val window = core.present() ?: return@repeat
            assertTrue(window.x >= 0f && window.x + window.width <= window.frameWidth)
            assertTrue(window.y >= 0f && window.y + window.height <= window.frameHeight)
            assertEquals(284f, window.width, 0.01f)
            assertEquals(160f, window.height, 0.01f)
            assertTrue(window.offset >= last)
            last = window.offset
        }

        // The finger rests: the view catches up
        assertAt(284f, 160f, core.present(0.2f))
    }

    @Test
    fun aCloseUpSpringsBackToTheMiddle() {
        listOf(GameScene.TEXT, GameScene.BATTLE, GameScene.MENU, GameScene.OFF).forEach { scene ->
            val core = LateCore(wide, 1f)
            core.present(2f)
            core.camera.onSticks(-1f, 1f, false)
            core.present(3f)
            core.scene = scene
            core.present(2f)

            assertEquals(GbaExpandArea(22, 0), core.shown)
            assertNull(core.present())
            // And the stick has a say again once it's over
            core.scene = GameScene.FIELD
            assertTrue(core.present(2f)!!.offset < -100f)
        }
    }

    @Test
    fun walkingEasesBackAndTheStickKeepsThePlayerInView() {
        val core = LateCore(wide, 1f)
        core.present(2f)
        core.camera.onSticks(1f, 0f, false)
        core.present(3f)
        core.camera.onKey(Input.LEFT, true)
        assertAt(284f / 2f - WideCamera.PLAYER_KEEP, 0f, core.present(2f))

        core.camera.onSticks(0f, 0f, false)
        assertNull(core.present(3f))
    }

    @Test
    fun theWindowFollowsTheFrameItIsCutFrom() {
        val camera = WideCamera().apply {
            screen = CameraScreen.GBA
            showHeight = 160
        }
        val frame = WideCameraFrame(284, 328, 0, false, frameMargin = 22, gameScene = GameScene.FIELD, maxWidth = 568)
        repeat(60) { camera.update(frame, WideCameraInput(), WideCameraRequest.NONE, 1 / 60f) }
        val before = camera.update(frame, WideCameraInput(dragFraction = -10f / 284f, isTouching = true), WideCameraRequest.NONE, 1 / 60f)!!
        assertEquals(32f, before.x, 0.01f)

        // The same view cut from a frame the core drew 7 pixels right and 3 up of the middle
        val window = camera.update(frame.copy(frameOffsetX = 7, frameOffsetY = -3), WideCameraInput(isTouching = true), WideCameraRequest.NONE, 1 / 60f)!!
        assertEquals(25f, window.x, 0.01f)
        assertEquals(25f, window.y, 0.01f)
        assertAt(10f, 0f, window)
        // The game's own screen is where it is in that frame: 44 - 7 columns in, less the window's 25
        assertEquals(Rect(48, 0, 960, 640), getOneScreenDrawing(Rect(0, 0, 1136, 640), 328, 160, 22, window).topScreen!!.nativeRect)
    }

    @Test
    fun aFrameOfAnotherShapeDrawnOffCenterStillKnowsWhereTheScreenIs() {
        val camera = WideCamera().apply {
            screen = CameraScreen.GBA
            showHeight = 160
        }
        // The layout got wider than the frame, as with a fold while paused: all of the frame shows
        val frame = WideCameraFrame(400, 284, 0, false, gameScene = GameScene.FIELD, maxWidth = 768, frameOffsetX = 50)
        val window = camera.update(frame, WideCameraInput(), WideCameraRequest.NONE, 1 / 60f)!!

        assertTrue(window.fits(284))
        val drawing = getOneScreenDrawing(Rect(0, 0, 1136, 640), 284, 160, 0, window).topScreen!!
        assertEquals(Rect(0, 0, 1136, 640), drawing.drawRect)
        assertEquals(Rect(-112, 0, 960, 640), drawing.nativeRect)
    }

    @Test
    fun theBorderIsThereOnlyWhileTheCameraMoves() {
        val planner = GbaExpandAreaPlanner()
        assertEquals(GbaExpandArea(22, 0), planner.update(wide, 1f, 0f, 0f))
        assertNull(planner.update(wide, 1f, 0f, 0f))
        assertEquals(GbaExpandArea(44, 22, 3, -1), planner.update(wide, 1f, 2.6f, -1.2f))
        // At rest off center: a pixel for the fraction
        repeat(GbaExpandAreaPlanner.STILL_FRAMES - 1) { assertNull(planner.update(wide, 1f, 2.6f, -1.2f)) }
        assertEquals(GbaExpandArea(23, 1, 3, -1), planner.update(wide, 1f, 2.6f, -1.2f))
        // Zoomed out, and back in the middle: the plain view
        assertEquals(GbaExpandArea(165, 81, 3, -1), planner.update(wide, 2f, 2.6f, -1.2f))
        repeat(GbaExpandAreaPlanner.STILL_FRAMES) { planner.update(wide, 2f, 0f, 0f) }
        assertEquals(GbaExpandArea(164, 80), planner.update(wide, 2f, 0f, 0f))
        // Another session asks again
        planner.reset()
        assertEquals(GbaExpandArea(164, 80), planner.update(wide, 2f, 0f, 0f))
    }

    companion object {
        const val LATENCY = 4
    }
}
