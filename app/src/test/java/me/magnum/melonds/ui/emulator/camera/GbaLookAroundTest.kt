package me.magnum.melonds.ui.emulator.camera

import me.magnum.melonds.domain.model.EXPAND_BORDER
import me.magnum.melonds.domain.model.Input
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
import kotlin.math.roundToInt

/** The camera of a GBA game with EXPAND, whose core draws what the camera asks for a few frames later. */
class GbaLookAroundTest {
    private val wide = GbaExpandView(284, 160)

    // Draws 60 frames a second and shows each [delay] of its frames after the camera asked for it
    private class LateCore(view: GbaExpandView, startZoom: Float, delay: Int = 4, private val presentsPerFrame: Int = 1) {
        var scene = GameScene.FIELD
        var asked = view.getCameraArea(startZoom)
        var shown = asked
        val camera = WideCameraController(onCameraChanged = { _, _, _ -> }, gameScene = { scene }, onGbaAreaNeeded = { asked = it })
        private val queue = ArrayDeque(List(delay) { asked })
        private var now = 1L
        private var presents = 0

        init {
            showView(view, startZoom)
        }

        fun showView(view: GbaExpandView, startZoom: Float) {
            val settings = WideCameraSettings(view.showWidth, returnsToCenter = true, maxWidth = view.maxWidth, showHeight = view.showHeight, screen = CameraScreen.GBA)
            camera.setSettings(settings, startZoom)
        }

        fun present(): WideWindow? {
            val isNewFrame = presents++ % presentsPerFrame == 0
            if (isNewFrame) {
                shown = queue.removeFirst()
            }
            now += 16_666_667L / presentsPerFrame
            val window = camera.onFrame(now, 240 + 2 * shown.side, shown.rows, 0, frameOffsetX = shown.offsetX, frameOffsetY = shown.offsetY)
            if (isNewFrame) {
                queue.addLast(asked)
            }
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
        assertAt(0f, 0f, widest.present(2f))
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
            assertEquals(wide.getArea(zoom).side + EXPAND_BORDER, core.shown.side)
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
    fun aPanAtFullSpeedStartsAtOnceAndNeverJumps() {
        listOf(1f, 2f).forEach { zoom ->
            listOf(3, 4).forEach { delay ->
                listOf(1, 2).forEach { presentsPerFrame ->
                    val core = LateCore(wide, zoom, delay, presentsPerFrame)
                    core.present(4f)
                    core.camera.onSticks(1f, 1f, false)
                    val steadyStep = WideCamera.PAN_SPEED / (60 * presentsPerFrame)
                    var last = 0f
                    repeat(30 * presentsPerFrame) { frame ->
                        val window = core.present()!!
                        val step = window.offset - last
                        val case = "zoom $zoom, delay $delay, $presentsPerFrame presents a frame, frame $frame: $step"
                        assertTrue(case, step > 0f && step <= steadyStep + 1f)
                        assertEquals(case, window.offset, window.offsetY, 0.01f)
                        last = window.offset
                    }
                }
            }
        }
    }

    @Test
    fun aTurnToAWiderViewKeepsLookingThere() {
        val core = LateCore(GbaExpandView(240, 394), 1f)
        core.present(2f)
        core.camera.onSticks(1f, 0f, false)
        core.present(0.8f)
        core.camera.onSticks(0f, 0f, false)
        val offset = core.present(1f)!!.offset
        assertTrue(offset > 150f)

        // The last frames of the tall view are narrower than the new one
        core.showView(GbaExpandView(336, 160), 1f)
        assertAt(offset, 0f, core.present(1f))
        assertEquals(GbaExpandArea(48 + EXPAND_BORDER, EXPAND_BORDER, offset.roundToInt()), core.shown)
    }

    @Test
    fun aMoveFasterThanTheBorderStopsAtTheDrawnEdge() {
        val core = LateCore(wide, 1f)
        core.present(2f)
        core.camera.setTouching(true)
        var last = 0f
        repeat(20) {
            core.camera.onTouchMove(-0.1f, 1f, -0.05f)
            val window = core.present()!!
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

            assertEquals(GbaExpandArea(22 + EXPAND_BORDER, EXPAND_BORDER), core.shown)
            assertAt(0f, 0f, core.present())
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
        assertAt(0f, 0f, core.present(3f))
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
    fun theBorderIsTheSameAtRestAndOnTheMove() {
        val planner = GbaExpandAreaPlanner()
        assertEquals(GbaExpandArea(22 + 28, 28), planner.update(wide, 1f, 0f, 0f))
        assertNull(planner.update(wide, 1f, 0f, 0f))
        assertEquals(GbaExpandArea(22 + 28, 28, 3, -1), planner.update(wide, 1f, 2.6f, -1.2f))
        assertNull(planner.update(wide, 1f, 2.6f, -1.2f))
        assertEquals(GbaExpandArea(164 + 28, 80 + 28, 3, -1), planner.update(wide, 2f, 2.6f, -1.2f))
        // Another session asks again
        planner.reset()
        assertEquals(GbaExpandArea(164 + 28, 80 + 28, 3, -1), planner.update(wide, 2f, 2.6f, -1.2f))
    }
}
