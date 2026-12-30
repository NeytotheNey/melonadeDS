package me.magnum.melonds.ui.emulator.camera

import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.camera.GameScene
import me.magnum.melonds.domain.model.camera.LookBand
import me.magnum.melonds.domain.model.camera.LookBandPlanner
import me.magnum.melonds.domain.model.camera.WideCamera
import me.magnum.melonds.domain.model.camera.WideCameraRequest
import me.magnum.melonds.domain.model.camera.WideWindow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs
import kotlin.math.ceil

/** The camera of a DS game that looks around, whose core draws a view with the asked band a few frames later. */
class LookAroundTest {

    // A top screen as the core draws it: the wide view at a zoom step, or with a band that one and 32 more on each side of the window
    private data class View(val width: Int, val margin: Int, val offsetX: Int, val offsetY: Int)

    // Draws 60 frames a second and shows each [delay] of its frames after the camera asked for it
    private class LateCore(
        startZoom: Float = 1f,
        delay: Int = 4,
        limits: Int = ALL_LIMITS,
        private var maxWidth: Int = 768,
        private var showWidth: Int = SHOW_WIDTH,
    ) {
        var scene = GameScene.FIELD
        var sceneAsks = 0
        var limits = limits
        var renderZoom = startZoom
        var wingLines = 192
        var band = LookBand.NONE
        val asked = mutableListOf<LookBand>()
        val camera = WideCameraController(
            onCameraChanged = { _, _, _ -> },
            gameScene = { sceneAsks++; scene },
            onRenderZoomNeeded = { _, zoom -> renderZoom = zoom },
            lookLimits = { this.limits },
            onLookBandNeeded = { band = it; asked += it },
        )
        var shown = view()
        private val queue = ArrayDeque(List(delay) { shown })
        var frameNanos = 16_666_667L
        private var now = 1L

        init {
            camera.setSettings(settings(), startZoom)
        }

        private fun settings() = WideCameraSettings(showWidth, returnsToCenter = true, maxWidth = maxWidth)

        // Another layout, whose frames are there at once
        fun showAt(newShowWidth: Int, newMaxWidth: Int) {
            showWidth = newShowWidth
            maxWidth = newMaxWidth
            camera.setSettings(settings())
            queue.replaceAll { view() }
        }

        private fun view(): View {
            val steppedWidth = ceil(showWidth * renderZoom - 0.01f).toInt()
            val width = (steppedWidth + steppedWidth % 2).coerceAtMost(maxWidth)
            val margin = ((96 * (width - showWidth) + showWidth - 1) / showWidth).coerceAtMost(128)
            val (left, wing) = sides((width - 256) / 2, band.left, band.right, 248)
            val (top, rowsBelow) = sides(margin, band.top, band.bottom, 96)
            var right = wing
            var bottom = rowsBelow
            right += (left + right) % 2
            bottom += (top + bottom) % 2
            return View(256 + left + right, (top + bottom) / 2, (right - left) / 2, (bottom - top) / 2)
        }

        private fun sides(centered: Int, bandLow: Int, bandHigh: Int, limit: Int): Pair<Int, Int> {
            if (bandLow == 0 && bandHigh == 0) {
                return centered to centered
            }
            val most = maxOf(centered, limit)
            return (centered + bandLow + 32).coerceIn(centered, most) to (centered + bandHigh + 32).coerceIn(centered, most)
        }

        fun present(): WideWindow? {
            shown = queue.removeFirst()
            now += frameNanos
            val window = camera.onFrame(now, shown.width, shown.margin, wingLines, frameOffsetX = shown.offsetX, frameOffsetY = shown.offsetY)
            queue.addLast(view())
            if (window != null) {
                val case = "$window of $shown"
                assertTrue(case, window.x >= 0f && window.x + window.width <= window.frameWidth + 0.01f)
                assertTrue(case, window.y >= 0f && window.y + window.height <= window.frameHeight + 0.01f)
                assertTrue(case, window.fits(shown.width))
            } else {
                // Drawn without a camera, which shows the frame's middle
                assertEquals("no window of $shown", View(showWidth, 0, 0, 0), shown)
            }
            return window
        }

        fun present(seconds: Float): WideWindow? = (1..(seconds * 60).toInt()).map { present() }.last()
    }

    private fun assertAt(x: Float, y: Float, window: WideWindow?) {
        assertEquals(x, window?.offset ?: 0f, 0.01f)
        assertEquals(y, window?.offsetY ?: 0f, 0.01f)
    }

    @Test
    fun theViewReachesTheEndOfTheMarginsAtEachZoom() {
        listOf(1f, 1.25f, 1.5f, 2f).forEach { zoom ->
            val core = LateCore(zoom)
            core.present(2f)
            val x = (376f - SHOW_WIDTH * zoom / 2f).coerceAtLeast(0f)
            val y = (192f - 96f * zoom).coerceAtLeast(0f)
            core.camera.onSticks(1f, -1f, false)
            assertAt(x, -y, core.present(3f))
            core.camera.onSticks(-1f, 1f, false)
            val window = core.present(4f)!!
            assertAt(-x, y, window)
            assertEquals(zoom, window.zoom, 0.001f)
            assertEquals(192f * zoom, window.height, 0.01f)
        }
        // 128 + 248 - 342 / 2 and 96 + 96 - 192 / 2
        val core = LateCore()
        core.present(2f)
        core.camera.onSticks(1f, 1f, false)
        assertAt(205f, 96f, core.present(3f))
        assertEquals(View(548, 48, 103, 48), core.shown)
    }

    @Test
    fun theWidestViewHasNoRoomToMove() {
        val core = LateCore(768f / SHOW_WIDTH)
        core.present(2f)
        core.camera.onSticks(1f, 1f, false)
        assertAt(0f, 0f, core.present(2f))
        assertEquals(listOf(LookBand.NONE), core.asked)
    }

    @Test
    fun atRestItAsksForNoBandOnceAndShowsTheWholeFrame() {
        val core = LateCore()
        assertNull(core.present(5f))
        assertEquals(listOf(LookBand.NONE), core.asked)
        assertEquals(View(SHOW_WIDTH, 0, 0, 0), core.shown)
    }

    @Test
    fun aRendererThatCantLookAroundKeepsTheFrame() {
        val core = LateCore(limits = 0)
        core.present(2f)
        core.camera.onSticks(1f, 1f, false)
        assertNull(core.present(2f))
        assertEquals(listOf(LookBand.NONE), core.asked)
    }

    @Test
    fun aFullPanMovesEvenly() {
        listOf(3, 4, 6).forEach { delay ->
            val core = LateCore(delay = delay)
            core.present(2f)
            core.camera.onSticks(1f, 0f, false)
            // The first frames have no room yet, so the view waits for the first wider one
            repeat(delay + 1) { core.present() }
            var last = core.present()?.offset ?: 0f
            assertTrue("$delay: $last", last in 1f..15f)
            while (last < 180f) {
                val offset = core.present()!!.offset
                assertTrue("$delay: $last to $offset", offset - last > 0f && offset - last <= 2f * WideCamera.PAN_SPEED / 60f)
                last = offset
            }
        }
    }

    @Test
    fun theBandIsTheShownPanAndTheWayAheadOfIt() {
        val core = LateCore()
        core.present(2f)
        core.camera.onSticks(1f, 0f, false)
        core.present(0.5f)
        val shown = core.present()!!.offset
        assertEquals(ceil(-shown).toInt(), core.band.left)
        assertTrue("${core.band} at $shown", core.band.right > shown + 10f && core.band.right <= shown + 49f)
        assertEquals(0, core.band.top)
        assertEquals(0, core.band.bottom)

        // At rest all of it is the pan's
        core.camera.setScriptRequest(WideCameraRequest(pan = 100.5f))
        core.present(1f)
        assertEquals(LookBand(-100, 101), core.band)

        // A far jump asks for a part of the way at a time
        core.camera.setScriptRequest(WideCameraRequest(pan = -205f))
        val jumping = core.present()!!.offset
        assertEquals(ceil(48f - jumping).toInt(), core.band.left)
    }

    @Test
    fun walkingBringsItBackAndTheBandGoesAfterAHold() {
        // The hold is as long at any frame rate
        listOf(60, 20).forEach { fps ->
            val core = LateCore()
            core.present(2f)
            core.camera.onSticks(1f, 1f, false)
            core.present(3f)
            core.frameNanos = 1_000_000_000L / fps
            core.camera.onSticks(0f, 0f, false)
            core.camera.onKey(Input.LEFT, true)
            var framesAtRest = 0
            while (core.band != LookBand.NONE) {
                val window = core.present()
                if (window == null || (window.offset == 0f && window.offsetY == 0f)) framesAtRest++
            }

            val holdFrames = (LookBandPlanner.HOLD_SECONDS * fps).toInt()
            assertTrue("$fps: $framesAtRest", framesAtRest in holdFrames..holdFrames + 2)
            assertNull(core.present(0.2f))
        }
    }

    @Test
    fun eachAxisHasItsOwnHold() {
        val core = LateCore()
        core.present(2f)
        core.camera.onSticks(1f, 0f, false)
        core.present(1f)
        assertEquals(0, core.band.bottom)
        core.camera.setScriptRequest(WideCameraRequest(pan = 0f, panY = 40f))
        core.present(4f)
        assertEquals(LookBand(0, 0, -40, 40), core.band)
    }

    @Test
    fun walkingWithTheStickFollowsItWithThePlayerInView() {
        val core = LateCore()
        core.present(2f)
        core.camera.onKey(Input.RIGHT, true)
        core.camera.onSticks(1f, 0f, false)
        assertAt(SHOW_WIDTH / 2f - WideCamera.PLAYER_KEEP, 0f, core.present(2f))
    }

    @Test
    fun aCloseUpSpringsBackToTheMiddle() {
        listOf(GameScene.TEXT, GameScene.BATTLE, GameScene.MENU, GameScene.OFF).forEach { scene ->
            val core = LateCore(1.5f)
            core.present(2f)
            core.camera.onSticks(-1f, 1f, false)
            core.present(3f)
            core.scene = scene
            val window = core.present(4f)!!

            assertAt(0f, 0f, window)
            assertEquals(1f, window.zoom, 0.001f)
            assertEquals(LookBand.NONE, core.band)
        }
    }

    @Test
    fun aHoldSwappedScreensAndTheCameraGoingOffLeaveTheBand() {
        val stops = listOf<(LateCore) -> Unit>(
            { it.camera.setScriptRequest(WideCameraRequest(holdNative = true)) },
            { it.camera.setScreensSwapped(true) },
            { it.camera.setSettings(null) },
            { it.limits = 0 },
        )
        stops.forEachIndexed { index, stop ->
            val core = LateCore()
            core.present(2f)
            core.camera.onSticks(1f, 1f, false)
            core.present(3f)
            stop(core)
            if (index == 2) {
                core.camera.onFrame(Long.MAX_VALUE, core.shown.width, core.shown.margin, 192, frameOffsetX = core.shown.offsetX, frameOffsetY = core.shown.offsetY)
            } else {
                core.present(3f)
            }
            assertEquals("$index", LookBand.NONE, core.band)
        }
    }

    @Test
    fun aStopAfterAFullLookIsInTheMiddleAtOnce() {
        val stops = listOf<(LateCore) -> Unit>(
            { it.camera.setScriptRequest(WideCameraRequest(holdNative = true)) },
            { it.camera.setScreensSwapped(true) },
            { it.wingLines = 0 },
        )
        for (stop in stops) {
            for (zoom in listOf(1f, 1.25f, 1.5f)) {
                for (stick in listOf(-1f, 1f)) {
                    val core = LateCore(zoom)
                    // A game the field read doesn't know, whose wing lines count
                    core.scene = GameScene.UNKNOWN
                    core.present(2f)
                    core.camera.onSticks(stick, stick, false)
                    core.present(3f)
                    stop(core)
                    repeat(180) {
                        val window = core.present()
                        assertAt(0f, 0f, window)
                        assertEquals(SHOW_WIDTH.toFloat(), window?.width ?: SHOW_WIDTH.toFloat(), 0.01f)
                    }
                }
            }
        }
    }

    @Test
    fun anotherSessionAsksAgain() {
        val core = LateCore()
        core.present(2f)
        core.asked.clear()
        core.camera.setState(WideCameraState(session = 1, WideCameraSettings(SHOW_WIDTH, returnsToCenter = true, maxWidth = 768), startZoom = 1f))
        core.present(1f)
        assertEquals(listOf(LookBand.NONE), core.asked)
    }

    @Test
    fun aScriptsPanWorksAt1xAndIsClampedToTheMargins() {
        val core = LateCore()
        core.present(2f)
        core.camera.setScriptRequest(WideCameraRequest(pan = 100f, panY = -20f))
        assertAt(100f, -20f, core.present(1f))
        core.camera.setScriptRequest(WideCameraRequest(pan = -1000f, panY = 1000f))
        assertAt(-205f, 96f, core.present(1f))
    }

    @Test
    fun aGameWhoseWingsEndHoldsTheViewThere() {
        // Near a level's start: 20 columns at the left, 112 at the right, no rows
        val core = LateCore(limits = 20 or (112 shl 8) or (1 shl 24))
        core.present(2f)
        core.camera.onSticks(1f, 1f, false)
        assertAt(69f, 0f, core.present(2f))
        core.camera.onSticks(-1f, 1f, false)
        assertAt(0f, 0f, core.present(2f))
    }

    @Test
    fun zoomingOutWhileLookingKeepsTheRowsFull() {
        val core = LateCore()
        core.present(2f)
        core.camera.onSticks(1f, 0f, false)
        core.present(2f)
        core.camera.onSticks(0f, 0f, false)
        core.camera.onZoomPress()
        repeat(120) {
            val window = core.present()!!
            assertEquals(192f * window.zoom, window.height, 0.1f)
        }
        val window = core.present()!!
        assertEquals(1.25f, window.zoom, 0.001f)
        assertAt(376f - SHOW_WIDTH * 1.25f / 2f, 0f, window)
    }

    @Test
    fun aDragFollowsTheFingerOnceTheBandIsThere() {
        val core = LateCore()
        core.present(2f)
        core.camera.setTouching(true)
        repeat(20) {
            core.camera.onTouchMove(-3f / SHOW_WIDTH, 1f, -1f / 192f)
            core.present()
        }
        val window = core.present(0.2f)!!
        assertTrue("$window", abs(window.offset - 60f) < 0.1f && abs(window.offsetY - 20f) < 0.1f)
    }

    @Test
    fun withoutRoomToZoomItLooksAroundAt1xAndDropsZoomPresses() {
        val core = LateCore(startZoom = 1.5f, maxWidth = FULL_WIDTH, showWidth = FULL_WIDTH)
        assertNull(core.present(2f))
        assertEquals(View(FULL_WIDTH, 0, 0, 0), core.shown)
        assertEquals(listOf(LookBand.NONE), core.asked)

        assertTrue(core.camera.isEnabled)
        core.camera.onZoomPress()
        core.camera.onSticks(1f, 1f, false)
        val window = core.present(3f)!!
        // 128 + 248 - 426 / 2
        assertAt(163f, 96f, window)
        assertEquals(1f, window.zoom, 0f)
        core.camera.onSticks(-1f, -1f, false)
        assertAt(-163f, -96f, core.present(4f))

        // Room again: the remembered zoom, not a step past it from the press
        core.showAt(SHOW_WIDTH, 768)
        assertEquals(1.5f, core.present(2f)!!.zoom, 0.001f)
    }

    @Test
    fun withoutRoomToZoomOrLookAroundTheCameraIsOff() {
        val core = LateCore(limits = 0, maxWidth = FULL_WIDTH, showWidth = FULL_WIDTH)
        core.camera.onSticks(1f, 1f, false)
        assertNull(core.present(2f))
        assertFalse(core.camera.isEnabled)
        assertEquals(0, core.sceneAsks)
        assertEquals(listOf(LookBand.NONE), core.asked)

        // Another renderer, and back
        core.limits = ALL_LIMITS
        assertAt(163f, 96f, core.present(3f))
        assertTrue(core.camera.isEnabled)
        core.limits = 0
        assertNull(core.camera.onFrame(Long.MAX_VALUE, core.shown.width, core.shown.margin, 192, frameOffsetX = core.shown.offsetX, frameOffsetY = core.shown.offsetY))
        assertFalse(core.camera.isEnabled)
        assertEquals(LookBand.NONE, core.band)
    }

    companion object {
        private const val SHOW_WIDTH = 342
        // A layout as wide as the widest view, which leaves the zoom no room
        private const val FULL_WIDTH = 426
        private const val ALL_LIMITS = 248 or (248 shl 8) or (96 shl 16) or (1 shl 24)
    }
}
