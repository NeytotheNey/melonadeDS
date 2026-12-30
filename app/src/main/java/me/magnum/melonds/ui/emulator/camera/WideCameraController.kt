package me.magnum.melonds.ui.emulator.camera

import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.camera.CameraScreen
import me.magnum.melonds.domain.model.camera.GameScene
import me.magnum.melonds.domain.model.camera.GbaExpandArea
import me.magnum.melonds.domain.model.camera.GbaExpandAreaPlanner
import me.magnum.melonds.domain.model.camera.GbaExpandView
import me.magnum.melonds.domain.model.camera.LookBand
import me.magnum.melonds.domain.model.camera.LookBandPlanner
import me.magnum.melonds.domain.model.camera.LookLimits
import me.magnum.melonds.domain.model.camera.WideCamera
import me.magnum.melonds.domain.model.camera.WideCameraInput
import me.magnum.melonds.domain.model.camera.WideCameraRequest
import me.magnum.melonds.domain.model.camera.WideWindow
import me.magnum.melonds.domain.model.render.FrameGuard
import kotlin.math.abs

/** The camera's settings for the shown layout: [showWidth] is the layout width, [maxWidth] the widest frame (0 = frame width), [showHeight] the rows at 1x. */
data class WideCameraSettings(
    val showWidth: Int,
    val returnsToCenter: Boolean,
    val zoomsInOnText: Boolean = true,
    val maxWidth: Int = 0,
    val showHeight: Int = SCREEN_HEIGHT,
    val screen: CameraScreen = CameraScreen.DS,
) {
    /** Whether a DS game's camera has no room to zoom out, so it only looks around. */
    val isLookOnly get() = !screen.isDrawnAroundCamera && maxWidth in 1..showWidth

    /** Whether the camera has anything to do while the core's look limits are [packedLimits]. */
    fun isOn(packedLimits: Int) = !isLookOnly || packedLimits != 0
}

/** The camera's state: [session] tells game sessions apart, [settings] is null while off, [startZoom] is the last picked zoom. */
data class WideCameraState(val session: Int, val settings: WideCameraSettings?, val startZoom: Float)

/** Collects the player's camera input and scripts' requests and moves the [WideCamera] once per presented frame on the render thread. */
class WideCameraController(
    private val onZoomPicked: (session: Int, zoom: Float) -> Unit = { _, _ -> },
    private val onCameraChanged: (x: Float, zoom: Float, y: Float) -> Unit,
    private val gameScene: () -> Int = { GameScene.UNKNOWN },
    private val onRenderZoomNeeded: (session: Int, zoom: Float) -> Unit = { _, _ -> },
    private val onGbaAreaNeeded: (GbaExpandArea) -> Unit = {},
    private val lookLimits: () -> Int = { 0 },
    private val onLookBandNeeded: (LookBand) -> Unit = {},
) {

    private val lock = Any()
    private val camera = WideCamera()

    // Guarded by lock
    private var session = 0
    private var settings: WideCameraSettings? = null
    private var startZoom = 1f
    private var request = WideCameraRequest.NONE
    private var areScreensSwapped = false
    private var stickX = 0f
    private var stickY = 0f
    private var leftStickMoving = false
    private val heldDirections = mutableSetOf<Input>()
    private var zoomPresses = 0
    private var dragFraction = 0f
    private var dragFractionY = 0f
    private var pinchScale = 1f
    private var isTouching = false
    private var lastFrameNanos = 0L
    // The render zoom last asked for, NaN until the camera's first frame in this session and settings, so it's always asked for once
    private var renderZoom = Float.NaN
    // Frames in a row a narrower render zoom has been ready to ask for
    private var shrinkFrames = 0
    // What the core draws for a GBA game's camera, and the layout's view it's worked out from
    private val areaPlanner = GbaExpandAreaPlanner()
    private var expandView = GbaExpandView()
    // What the core draws for a DS game's camera past the zoom step's view
    private val lookBandPlanner = LookBandPlanner()
    private var lastPackedLimits = 0
    // Reused for every frame, so a moving camera allocates only its window
    private val input = WideCameraInput()

    // NaN until the first frame, so a recreated controller always tells the scripts where the camera is
    private var sentX = Float.NaN
    private var sentZoom = Float.NaN
    private var sentY = Float.NaN

    /** Whether the shown layout has a camera, on or only waiting for frames that can look around. */
    val hasSettings: Boolean
        get() = synchronized(lock) { settings != null }

    /** Whether the camera is on for the shown layout and the frames so far, so its input is worth sending. */
    val isEnabled: Boolean
        get() = synchronized(lock) { settings?.isOn(lastPackedLimits) == true }

    /** Whether it is on for a GBA game, whose only screen is the layout's top one, swapped or not. */
    val isOnForOneScreen: Boolean
        get() = synchronized(lock) { settings?.screen == CameraScreen.GBA }

    /** Sets the camera state from the view model; a new session starts over, null settings switch it off, a change drops held input. */
    fun setState(state: WideCameraState) = synchronized(lock) {
        if (state.session != session) {
            session = state.session
            applySettings(null)
            setLookLimits(0)
            lookBandPlanner.reset()
        }
        startZoom = state.startZoom
        applySettings(state.settings)
    }

    /** [setState] within the current session. */
    fun setSettings(newSettings: WideCameraSettings?, newStartZoom: Float = startZoom) = synchronized(lock) {
        startZoom = newStartZoom
        applySettings(newSettings)
    }

    // Under lock
    private fun applySettings(newSettings: WideCameraSettings?) {
        if (newSettings == null) {
            camera.reset()
            // Presses wait for a frame that can apply them, but not past the camera going off
            zoomPresses = 0
        }
        // Coming on or getting room to zoom starts at the game's remembered zoom; another change of the shown width (a fold, say) keeps the zoom that's there
        if (newSettings != null && settings?.isLookOnly != false) {
            camera.setPlayerZoom(startZoom)
        }
        if (newSettings != settings) {
            clearHeldInput()
            // A new shown width changes what the zoom renders at, and the view model works it out again, so it's told where the zoom is
            renderZoom = Float.NaN
            shrinkFrames = 0
            areaPlanner.reset()
            expandView = newSettings?.let { GbaExpandView(it.showWidth, it.showHeight) } ?: GbaExpandView()
        }
        settings = newSettings
        camera.returnsToCenter = newSettings?.returnsToCenter ?: true
        camera.zoomsInOnText = newSettings?.zoomsInOnText ?: true
        camera.showHeight = newSettings?.showHeight ?: SCREEN_HEIGHT
        camera.screen = newSettings?.screen ?: CameraScreen.DS
    }

    // Under lock; new ones only when they changed, as this runs every frame
    private fun setLookLimits(packedLimits: Int) {
        if (packedLimits != lastPackedLimits) {
            lastPackedLimits = packedLimits
            camera.lookLimits = LookLimits.unpack(packedLimits)
        }
    }

    fun setScriptRequest(newRequest: WideCameraRequest) = synchronized(lock) {
        request = newRequest
    }

    fun setScreensSwapped(swapped: Boolean) = synchronized(lock) {
        areScreensSwapped = swapped
    }

    /** The right stick's X and Y (-1 to 1, right and down positive) and whether the left stick is pushed. */
    fun onSticks(rightX: Float, rightY: Float, isLeftStickPushed: Boolean) = synchronized(lock) {
        stickX = rightX
        stickY = rightY
        leftStickMoving = isLeftStickPushed
    }

    /** A DS input went down or up; the D-pad counts as the player moving. */
    fun onKey(input: Input, isPressed: Boolean) = synchronized(lock) {
        if (input == Input.UP || input == Input.DOWN || input == Input.LEFT || input == Input.RIGHT) {
            if (isPressed) heldDirections.add(input) else heldDirections.remove(input)
        }
    }

    /** A Camera Zoom press: the next zoom step, or 1x after the widest. */
    fun onZoomPress() = synchronized(lock) {
        zoomPresses++
    }

    /** A touch on the wide screen: [dragFraction] and [dragFractionY] of its drawn size moved, fingers spread by [pinchScale]. */
    fun onTouchMove(dragFraction: Float, pinchScale: Float, dragFractionY: Float = 0f) = synchronized(lock) {
        this.dragFraction += dragFraction
        this.dragFractionY += dragFractionY
        this.pinchScale *= pinchScale
    }

    fun setTouching(touching: Boolean) = synchronized(lock) {
        isTouching = touching
    }

    /** Forgets the sticks, D-pad and touch, for when their releases won't come. */
    fun releaseHeldInput() = synchronized(lock) {
        clearHeldInput()
    }

    // Under lock
    private fun clearHeldInput() {
        stickX = 0f
        stickY = 0f
        leftStickMoving = false
        heldDirections.clear()
        isTouching = false
        dragFraction = 0f
        dragFractionY = 0f
        pinchScale = 1f
    }

    /** Moves the camera for a presented frame, which the core drew [frameOffsetX] and [frameOffsetY] off center, and returns its window, or null to draw without a camera; render thread. */
    fun onFrame(
        nowNanos: Long,
        frameWidth: Int,
        frameMargin: Int,
        topWingLines: Int,
        frameGuard: FrameGuard = FrameGuard.NONE,
        frameOffsetX: Int = 0,
        frameOffsetY: Int = 0,
    ): WideWindow? {
        // MelonInstance keeps the guard within the frame already, as getScreensDrawing does too
        val guard = frameGuard.coercedTo(frameWidth, frameMargin)
        val shownWidth = guard.shownWidth(frameWidth)
        val shownMargin = guard.shownMargin(frameMargin)
        var pickedZoom: Float? = null
        var pickedSession = 0
        var neededRenderZoom: Float? = null
        var neededArea: GbaExpandArea? = null
        var neededBand: LookBand? = null
        // Only asked while the camera is on, since asking keeps the native read running; outside the lock, as it goes into the native code
        val askedSettings = synchronized(lock) { settings }
        val packedLimits = if (askedSettings != null) lookLimits() else 0
        val scene = if (askedSettings?.isOn(packedLimits) == true) gameScene() else GameScene.UNKNOWN
        val window = synchronized(lock) {
            setLookLimits(packedLimits)
            val currentSettings = settings?.takeIf { it.isOn(packedLimits) }
            val deltaSeconds = if (lastFrameNanos == 0L) 0f else (nowNanos - lastFrameNanos) / 1e9f
            lastFrameNanos = nowNanos
            input.stickX = stickX
            input.stickY = stickY
            input.zoomPresses = zoomPresses
            input.dragFraction = dragFraction
            input.dragFractionY = dragFractionY
            input.pinchScale = pinchScale
            input.isTouching = isTouching
            input.isPlayerMoving = heldDirections.isNotEmpty() || leftStickMoving
            dragFraction = 0f
            dragFractionY = 0f
            pinchScale = 1f
            if (currentSettings == null) {
                camera.reset()
                zoomPresses = 0
                neededBand = lookBandPlanner.release()
                null
            } else {
                camera.update(
                    currentSettings.showWidth,
                    shownWidth,
                    shownMargin,
                    topWingLines,
                    // A GBA game has one screen, which a script's swap leaves as it is
                    areScreensSwapped && currentSettings.screen == CameraScreen.DS,
                    input,
                    request,
                    deltaSeconds,
                    scene,
                    currentSettings.maxWidth,
                    frameOffsetX,
                    frameOffsetY,
                ).also {
                    // Whatever the camera couldn't apply yet (a frame from before the wide one) waits for the next frame, but not for room to zoom
                    zoomPresses = if (currentSettings.isLookOnly) 0 else input.zoomPresses
                    pickedZoom = camera.takePickedZoom()
                    pickedSession = session
                    neededRenderZoom = updateRenderZoom(currentSettings, shownWidth)
                    if (currentSettings.screen.isDrawnAroundCamera) {
                        neededArea = areaPlanner.update(expandView, renderZoom, camera.shownPan, camera.shownPanY)
                    } else {
                        neededBand = lookBandPlanner.update(camera, currentSettings.showWidth, renderZoom)
                    }
                }
            }
        }
        pickedZoom?.let { onZoomPicked(pickedSession, it) }
        neededRenderZoom?.let { onRenderZoomNeeded(pickedSession, it) }
        neededArea?.let { onGbaAreaNeeded(it) }
        neededBand?.let { onLookBandNeeded(it) }

        val x = window?.offset ?: 0f
        val zoom = window?.zoom ?: 1f
        val y = window?.offsetY ?: 0f
        // Small moves aren't worth telling the scripts about, but landing back in the middle at 1x always is (as is the first frame)
        val isBackAtRest = x == 0f && y == 0f && zoom == 1f && (sentX != 0f || sentY != 0f || sentZoom != 1f)
        if (isBackAtRest || abs(x - sentX) >= CHANGE_THRESHOLD || abs(y - sentY) >= CHANGE_THRESHOLD || abs(zoom - sentZoom) >= CHANGE_THRESHOLD / 256f) {
            sentX = x
            sentZoom = zoom
            sentY = y
            onCameraChanged(x, zoom, y)
        }
        return window
    }

    // Under lock, after the camera's update: the render zoom to ask for, or null to keep the last one
    private fun updateRenderZoom(currentSettings: WideCameraSettings, frameWidth: Int): Float? {
        val maxZoom = WideCamera.getMaxZoom(currentSettings.showWidth, frameWidth, currentSettings.maxWidth)
        val needed = WideCamera.getRenderZoom(camera.playerZoom, maxZoom)
        // Wider at once, so a zoom-out waits only for the resize
        if (renderZoom.isNaN() || needed > renderZoom) {
            shrinkFrames = 0
            renderZoom = needed
            return needed
        }
        // Narrower once the fingers are off and the zoom-in has eased all the way, for a few frames in a row
        val isShrinkReady = needed < renderZoom && !isTouching && camera.shownZoom <= needed + 1e-3f
        shrinkFrames = if (isShrinkReady) shrinkFrames + 1 else 0
        if (shrinkFrames < SHRINK_FRAMES) {
            return null
        }
        shrinkFrames = 0
        renderZoom = needed
        return needed
    }

    companion object {
        // Frames a narrower render zoom has to be ready for before it's asked for
        const val SHRINK_FRAMES = 6
        // In DS pixels (and that much of a 256 wide window for the zoom)
        private const val CHANGE_THRESHOLD = 0.05f
    }
}
