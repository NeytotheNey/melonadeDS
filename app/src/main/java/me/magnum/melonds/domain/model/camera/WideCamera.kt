package me.magnum.melonds.domain.model.camera

import me.magnum.melonds.domain.model.GBA_SCREEN_HEIGHT
import me.magnum.melonds.domain.model.GBA_SCREEN_WIDTH
import me.magnum.melonds.domain.model.MAX_WIDE_VIEW_MARGIN
import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.pow
import kotlin.math.sign

/** The screen a camera widens: the game's own columns and rows, and the narrowest show width that has a camera. */
data class CameraScreen(
    val width: Int,
    val height: Int,
    val minShowWidth: Int,
    // The widest zoom follows the layout's shape, so the player's zoom comes back once there is room for it again
    val keepsPlayerZoom: Boolean = false,
    // The core draws the frame around the camera, so the view can leave the game's own screen, at 1x too
    val isDrawnAroundCamera: Boolean = false,
) {
    companion object {
        // A DS game has a camera only when it's shown wide
        val DS = CameraScreen(SCREEN_WIDTH, SCREEN_HEIGHT, SCREEN_WIDTH + 1)
        val GBA = CameraScreen(GBA_SCREEN_WIDTH, GBA_SCREEN_HEIGHT, GBA_SCREEN_WIDTH, keepsPlayerZoom = true, isDrawnAroundCamera = true)
    }
}

/** The part of the frame the wide screen shows: columns and rows of the top screen's half, in the game's pixels. */
data class WideWindow(
    val showWidth: Int,
    val frameWidth: Int,
    val x: Float,
    val width: Float,
    val frameHeight: Int = SCREEN_HEIGHT,
    val y: Float = 0f,
    val height: Float = SCREEN_HEIGHT.toFloat(),
    // The rows shown at 1x: a DS top screen's, more in a GBA game's tall view
    val showHeight: Int = SCREEN_HEIGHT,
    val screen: CameraScreen = CameraScreen.DS,
    // How far the frame's middle is right of and below the middle of the game's own screen, for a frame drawn where the camera was
    val frameOffsetX: Int = 0,
    val frameOffsetY: Int = 0,
) {

    // The window's offset from the middle of the game's screen in DS pixels, what melon.wide.camera() calls x
    val offset get() = x + width / 2f - frameWidth / 2f + frameOffsetX

    // The same down the frame (down is positive), melon.wide.camera()'s y
    val offsetY get() = y + height / 2f - frameHeight / 2f + frameOffsetY

    // The frame's columns left of the game's own screen and its rows above it, negative where that is cut off
    val nativeLeft get() = (frameWidth - screen.width) / 2f - frameOffsetX
    val nativeTop get() = (frameHeight - screen.height) / 2f - frameOffsetY

    // 1 at the show width, more when zoomed out
    val zoom get() = width / showWidth

    // The frame's rows above (and below) the game's own, so its line 0 is row margin
    val margin get() = (frameHeight - screen.height) / 2

    /** Whether this is a window of a frame [shownFrameWidth] wide, not of one from before a width change. */
    fun fits(shownFrameWidth: Int): Boolean {
        val isPartOfFrame = showWidth < shownFrameWidth || showHeight < frameHeight || frameOffsetX != 0 || frameOffsetY != 0
        return frameWidth == shownFrameWidth && showWidth >= screen.minShowWidth && isPartOfFrame
    }

    companion object {
        /** The middle [showWidth] columns and [showHeight] rows, as a frame rendered at just those. */
        fun centered(
            showWidth: Int,
            frameWidth: Int,
            frameHeight: Int = SCREEN_HEIGHT,
            showHeight: Int = SCREEN_HEIGHT,
            screen: CameraScreen = CameraScreen.DS,
        ): WideWindow {
            // A frame from before a taller view has fewer rows
            val rows = minOf(showHeight, frameHeight)
            return WideWindow(
                showWidth,
                frameWidth,
                (frameWidth - showWidth) / 2f,
                showWidth.toFloat(),
                frameHeight,
                (frameHeight - rows) / 2f,
                rows.toFloat(),
                showHeight,
                screen,
            )
        }
    }
}

/** What running scripts ask of the camera with melon.wide: zoom and pan overrides, null to leave to the player. */
data class WideCameraRequest(val zoom: Float? = null, val pan: Float? = null, val holdNative: Boolean = false, val panY: Float? = null) {
    val isOff get() = zoom == null && pan == null && panY == null && !holdNative

    companion object {
        val NONE = WideCameraRequest()
    }
}

/** What a known Pokemon game is doing, as MelonEmulator.getGameScene returns it; numbers follow PokeDaisy's SCENE_*. */
object GameScene {
    // Not a game the field read knows (or not read yet): the camera keeps its generic rules
    const val UNKNOWN = -1
    // The overworld with nothing over it
    const val FIELD = 0
    // The overworld with a text box up: a conversation, a sign, a yes/no prompt
    const val TEXT = 1
    const val BATTLE = 3
    // Off the field: the title, the intro, any screen that isn't the overworld
    const val OFF = 4
    // The top screen faded all the way to black or white, between two maps or screens; it decides nothing, so the zoom holds through a door
    const val FADE = 5
    // A menu screen over the field (the party, the bag), and Gen 5's X menu
    const val MENU = 6
}

/** What the camera sees of one presented frame; update() also takes these singly to avoid allocations. */
data class WideCameraFrame(
    val showWidth: Int,
    val frameWidth: Int,
    val topWingLines: Int,
    val areScreensSwapped: Boolean,
    val frameMargin: Int = 0,
    val gameScene: Int = GameScene.UNKNOWN,
    val maxWidth: Int = 0,
    val frameOffsetX: Int = 0,
    val frameOffsetY: Int = 0,
)

/** The player's camera input since the last frame; mutable so WideCameraController can reuse one. */
data class WideCameraInput(
    var stickX: Float = 0f,
    var zoomPresses: Int = 0,
    var dragFraction: Float = 0f,
    var pinchScale: Float = 1f,
    var isTouching: Boolean = false,
    var isPlayerMoving: Boolean = false,
    var stickY: Float = 0f,
    var dragFractionY: Float = 0f,
)

/** The WideMelon camera: which window of the render-size frame the wide screen shows; not thread-safe. */
class WideCamera {

    // The player's zoom and pan, which the shown ones ease toward; a script's request replaces them while it lasts.
    private var targetZoom = 1f
    // The player's zoom before a narrower range clamped it, for CameraScreen.keepsPlayerZoom
    private var keptZoom = 1f
    private var targetPan = 0f
    private var targetPanY = 0f
    // What's shown
    private var zoom = 1f
    private var pan = 0f
    private var panY = 0f
    // How long the frame has been free to leave 1x, so a frame or two of wings after a menu doesn't zoom back out
    private var freeSeconds = 0f
    // Known games: whether the scene wants the 1x close-up, and for how long it hasn't (closeOverSince).
    private var isCloseWanted = true
    private var closeFreeSeconds = 0f
    private var isAfterFade = false
    private var afterFadeTextSeconds = 0f
    // Known games: the zoom's eased move from tweenFrom to tweenTarget; a NaN target restarts from the current zoom.
    private var tweenFrom = 1f
    private var tweenTarget = Float.NaN
    private var tweenElapsed = 0f
    private var tweenSeconds = 0f
    // Known games: the last known scene, used while the read gives UNKNOWN for a frame; reset() clears it.
    private var lastKnownScene = GameScene.UNKNOWN
    // Where the walking spring takes the view, or a player's drift back to the middle, NaN for the target
    private var springPan = Float.NaN
    private var springPanY = Float.NaN
    // Where the core drew the frame being shown
    private var frameOffsetX = 0
    private var frameOffsetY = 0
    // The last window handed out, handed out again while nothing moves
    private var lastWindow: WideWindow? = null

    /** The zoom the player last picked with the hotkey, for the caller to remember; null if no press since the last take. */
    private var pickedZoom: Float? = null

    var returnsToCenter = true

    // Known games: whether a text box (GameScene.TEXT) pulls in to 1x
    var zoomsInOnText = true

    // The rows shown at 1x and the screen the frame widens
    var showHeight = SCREEN_HEIGHT
    var screen = CameraScreen.DS

    // How far the core draws a DS game off center when asked (LookBand), so the view can leave the zoom step's frame; null if it doesn't
    var lookLimits: LookLimits? = null

    fun update(frame: WideCameraFrame, input: WideCameraInput, request: WideCameraRequest, deltaSeconds: Float): WideWindow? {
        return update(
            frame.showWidth,
            frame.frameWidth,
            frame.frameMargin,
            frame.topWingLines,
            frame.areScreensSwapped,
            input,
            request,
            deltaSeconds,
            frame.gameScene,
            frame.maxWidth,
            frame.frameOffsetX,
            frame.frameOffsetY,
        )
    }

    /** Moves the camera on by [deltaSeconds] and returns the window to show, or null if the frame isn't wide. */
    fun update(
        showWidth: Int,
        frameWidth: Int,
        frameMargin: Int,
        topWingLines: Int,
        areScreensSwapped: Boolean,
        input: WideCameraInput,
        request: WideCameraRequest,
        deltaSeconds: Float,
        gameScene: Int = GameScene.UNKNOWN,
        maxWidth: Int = 0,
        frameOffsetX: Int = 0,
        frameOffsetY: Int = 0,
    ): WideWindow? {
        this.frameOffsetX = frameOffsetX
        this.frameOffsetY = frameOffsetY
        val maxZoom = getMaxZoom(showWidth, frameWidth, maxWidth)
        if (screen.keepsPlayerZoom) {
            targetZoom = keptZoom
        }
        if (maxWidth > 0 && showWidth > 0) {
            // A known range clamps the player's zoom even on frames that go no further, so playerZoom stays in range.
            targetZoom = targetZoom.coerceIn(1f, max(1f, maxZoom))
        }
        if (showWidth < screen.minShowWidth || frameWidth < showWidth || (maxZoom <= 1f && !screen.isDrawnAroundCamera && lookLimits == null)) {
            // A frame from before the wide one, or no room to zoom out or look around: back to the middle, keeping the zoom.
            zoom = 1f
            // A core that draws around the camera has the view where it was looking in its next frames
            if (!screen.isDrawnAroundCamera) {
                resetPan()
            }
            freeSeconds = 0f
            tweenTarget = Float.NaN
            return getWholeFrameWindow(frameWidth, frameMargin)
        }

        val zoomInRange = targetZoom
        val window = move(showWidth, frameWidth, frameMargin, topWingLines, areScreensSwapped, input, request, deltaSeconds, gameScene, max(1f, maxZoom))
        if (targetZoom != zoomInRange) {
            keptZoom = targetZoom
        }
        // At 1x the core renders the show width, which is drawn as without a camera
        val isWindowed = frameWidth > showWidth || (!screen.isDrawnAroundCamera && (frameMargin > 0 || isFrameOffCenter))
        return if (isWindowed) window else getWholeFrameWindow(frameWidth, frameMargin)
    }

    // update once the frame is at least the show width and there's room to zoom out or look around
    private fun move(
        showWidth: Int,
        frameWidth: Int,
        frameMargin: Int,
        topWingLines: Int,
        areScreensSwapped: Boolean,
        input: WideCameraInput,
        request: WideCameraRequest,
        deltaSeconds: Float,
        gameScene: Int,
        maxZoom: Float,
    ): WideWindow {
        val frameHeight = screen.height + 2 * frameMargin.coerceAtLeast(0)
        val dt = deltaSeconds.coerceIn(0f, MAX_DELTA_SECONDS)
        // The widest this frame can show, less than maxZoom while a wider frame is on its way
        val frameZoom = getFrameZoom(showWidth, frameWidth, frameHeight)
        // Hotkey presses count even while 1x is held, so the step shows once it ends; a script's zoom drops them.
        if (input.zoomPresses > 0 && maxZoom > 1f) {
            if (request.zoom == null) {
                repeat(input.zoomPresses) { targetZoom = cycleZoom(targetZoom.coerceIn(1f, maxZoom), maxZoom) }
                pickedZoom = targetZoom
            }
            input.zoomPresses = 0
        }
        // Dual-screen 3D games aren't held: their top screen has wings every frame; holds end within 2 frames.
        if (gameScene != GameScene.UNKNOWN) {
            lastKnownScene = gameScene
        }
        val scene = lastKnownScene
        val isKnownGame = scene != GameScene.UNKNOWN
        val isHeldNative = request.holdNative || areScreensSwapped || (!isKnownGame && topWingLines < MIN_WING_LINES)
        if (isHeldNative) {
            // Straight to 1x and the middle, since the wings are black or don't belong to this screen; the player's zoom comes back after
            zoom = 1f
            resetPan()
            freeSeconds = 0f
            tweenTarget = Float.NaN
            // In a known game it comes back like after any close-up, CLOSE_RETURN_SECONDS after the hold ends, eased
            isCloseWanted = true
            closeFreeSeconds = 0f
            return getCenteredWindow(showWidth, frameWidth, frameHeight)
        }
        if (isKnownGame) {
            return updateForScene(showWidth, frameWidth, frameHeight, scene, input, request, dt, maxZoom, frameZoom)
        }
        tweenTarget = Float.NaN
        freeSeconds += dt
        if (freeSeconds < RESUME_SECONDS) {
            return getCenteredWindow(showWidth, frameWidth, frameHeight)
        }

        // Zoom: the script's, or the player's pinches (the hotkey's steps are in above)
        if (request.zoom != null) {
            targetZoom = request.zoom
        } else if (input.pinchScale > 0f && input.pinchScale != 1f) {
            targetZoom /= input.pinchScale
        }
        targetZoom = targetZoom.coerceIn(1f, maxZoom)
        // A pinch follows the fingers; either way the zoom is no wider than the frame.
        zoom = if (input.isTouching && request.zoom == null) targetZoom else approach(zoom, targetZoom, ZOOM_SECONDS, dt, ZOOM_SNAP)
        zoom = zoom.coerceAtMost(frameZoom)

        // Pan, each axis on its own: the script's, or the stick, a drag and the drift back to the middle
        val isStickIdle = abs(input.stickX) <= STICK_DEAD_ZONE && abs(input.stickY) <= STICK_DEAD_ZONE
        val isReturning = returnsToCenter && isStickIdle && !input.isTouching && input.isPlayerMoving
        val returnFactor = if (isReturning) exp(-dt / RETURN_SECONDS) else 1f
        springPan = if (isReturning && request.pan == null) 0f else Float.NaN
        springPanY = if (isReturning && request.panY == null) 0f else Float.NaN
        if (request.pan != null) {
            targetPan = request.pan
        } else {
            targetPan += getStickPan(input.stickX, dt)
            // The picture follows the finger, so the window moves the other way
            targetPan -= input.dragFraction * showWidth * zoom
            targetPan = returnToCenter(targetPan, returnFactor)
        }
        if (request.panY != null) {
            targetPanY = request.panY
        } else {
            targetPanY += getStickPan(input.stickY, dt)
            // A drag is a fraction of the picture's height, which shows the window's rows
            targetPanY -= input.dragFractionY * getWindowHeight(frameHeight, zoom, showHeight)
            targetPanY = returnToCenter(targetPanY, returnFactor)
        }
        targetPan = targetPan.clampPan(showWidth, frameWidth, targetZoom)
        val maxTargetPanY = getPanLimitY(frameHeight, targetZoom)
        targetPanY = targetPanY.coerceIn(-maxTargetPanY, maxTargetPanY)
        pan = if (input.isTouching && request.pan == null) targetPan else approach(pan, targetPan, PAN_SECONDS, dt, PAN_SNAP)
        panY = if (input.isTouching && request.panY == null) targetPanY else approach(panY, targetPanY, PAN_SECONDS, dt, PAN_SNAP)
        pan = pan.clampPan(showWidth, frameWidth, zoom)
        val maxPanY = getPanLimitY(frameHeight, zoom)
        panY = panY.coerceIn(-maxPanY, maxPanY)

        val width = (showWidth * zoom).coerceAtMost(frameWidth.toFloat())
        val height = getWindowHeight(frameHeight, zoom, showHeight)
        holdPanToFrame(frameWidth, width, frameHeight, height)
        val x = placeInFrame(frameWidth, width, pan, frameOffsetX)
        val y = placeInFrame(frameHeight, height, panY, frameOffsetY)
        return getWindow(showWidth, frameWidth, x, width, frameHeight, y, height)
    }

    /** [update] for a known Pokemon game, after PokeDaisy's WideCamera.frame, keeping our stick, drag, pinch and script input. */
    private fun updateForScene(
        showWidth: Int,
        frameWidth: Int,
        frameHeight: Int,
        gameScene: Int,
        input: WideCameraInput,
        request: WideCameraRequest,
        dt: Float,
        maxZoom: Float,
        frameZoom: Float,
    ): WideWindow {
        when (gameScene) {
            GameScene.FADE -> {
                isAfterFade = true
                afterFadeTextSeconds = 0f
            }
            GameScene.TEXT -> if (isAfterFade) afterFadeTextSeconds += dt
            else -> isAfterFade = false
        }
        val isFadeText = gameScene == GameScene.TEXT && isAfterFade && afterFadeTextSeconds < AFTER_FADE_TEXT_SECONDS
        val wantsClose = when {
            gameScene == GameScene.FIELD -> false
            // Decides nothing: still close if it was, and the time since the close-up keeps running if it wasn't
            gameScene == GameScene.FADE || isFadeText -> isCloseWanted
            gameScene == GameScene.TEXT -> zoomsInOnText
            else -> true
        }
        if (wantsClose) {
            isCloseWanted = true
            closeFreeSeconds = 0f
        } else {
            isCloseWanted = false
            closeFreeSeconds = (closeFreeSeconds + dt).coerceAtMost(CLOSE_RETURN_SECONDS)
        }
        val isClose = isCloseWanted || closeFreeSeconds < CLOSE_RETURN_SECONDS
        // Kept meaningful for the wing-line rules: held while pulled in, free to leave 1x otherwise
        freeSeconds = if (isClose) 0f else RESUME_SECONDS

        // Zoom: the script's, or the player's pinches (the hotkey's steps are in update), left alone while pulled in
        if (!isClose) {
            if (request.zoom != null) {
                targetZoom = request.zoom
            } else if (input.pinchScale > 0f && input.pinchScale != 1f) {
                targetZoom /= input.pinchScale
            }
        }
        targetZoom = targetZoom.coerceIn(1f, maxZoom)
        val shownTarget = if (isClose) 1f else targetZoom
        if (!isClose && input.isTouching && request.zoom == null) {
            // A pinch follows the fingers
            zoom = targetZoom
            tweenFrom = zoom
            tweenTarget = zoom
            tweenSeconds = 0f
        } else if (!isClose && request.zoom != null) {
            // A script's zoom eases as in other games, since a script may move it every frame, which would restart a timed move each time
            zoom = approach(zoom, targetZoom, ZOOM_SECONDS, dt, ZOOM_SNAP)
            tweenTarget = Float.NaN
        } else {
            if (shownTarget != tweenTarget) {
                // A new target starts a new move from wherever the zoom is: in at the pace of what's coming, back out slower
                tweenFrom = zoom
                tweenTarget = shownTarget
                tweenElapsed = 0f
                tweenSeconds = if (shownTarget < tweenFrom) PULL_IN_SECONDS else ZOOM_OUT_SECONDS
            } else {
                tweenElapsed += dt
            }
            val progress = if (tweenSeconds <= 0f) 1f else (tweenElapsed / tweenSeconds).coerceIn(0f, 1f)
            zoom = tweenFrom * (tweenTarget / tweenFrom).pow(smoothstep(progress))
            if (abs(zoom - shownTarget) < ZOOM_SNAP) {
                zoom = shownTarget
            }
        }
        if (zoom > frameZoom) {
            // A wider frame is on its way: all of this one, and the eased move starts over from it, so it doesn't jump once the frame comes
            zoom = frameZoom
            tweenFrom = frameZoom
            tweenElapsed = 0f
        }

        // Pan, each axis on its own
        val width = (showWidth * zoom).coerceAtMost(frameWidth.toFloat())
        val height = getWindowHeight(frameHeight, zoom, showHeight)
        val stickX = getStickStrength(input.stickX)
        val stickY = getStickStrength(input.stickY)
        val isWalking = returnsToCenter && input.isPlayerMoving && !input.isTouching
        // Where a spring pulls the view, and its time constant; 0 for none (standing)
        var springX = 0f
        var springY = 0f
        val springSeconds = when {
            isClose -> LOOK_SECONDS
            isWalking && (stickX != 0f || stickY != 0f) -> {
                // Follow the stick, keeping the player (the frame's middle) inside the window
                springX = stickX * max(0f, width / 2f - PLAYER_KEEP)
                springY = stickY * max(0f, height / 2f - PLAYER_KEEP)
                LOOK_SECONDS
            }
            isWalking -> WALK_RETURN_SECONDS
            else -> 0f
        }
        val maxPanY = getPanLimitY(frameHeight, zoom)
        // Pulled in, the middle wins over a script's pan, as with hold_native; walking, a script's pan wins over the springs
        if (springSeconds > 0f && (isClose || request.pan == null)) {
            pan = spring(pan, springX, dt, springSeconds).clampPan(showWidth, frameWidth, zoom)
            targetPan = pan
            springPan = springX.clampPan(showWidth, frameWidth, zoom)
        } else {
            springPan = Float.NaN
            targetPan = request.pan ?: (targetPan + getStickPan(input.stickX, dt) - input.dragFraction * showWidth * zoom)
            targetPan = targetPan.clampPan(showWidth, frameWidth, zoom)
            pan = if (input.isTouching && request.pan == null) targetPan else approach(pan, targetPan, PAN_SECONDS, dt, PAN_SNAP)
        }
        if (springSeconds > 0f && (isClose || request.panY == null)) {
            panY = spring(panY, springY, dt, springSeconds).coerceIn(-maxPanY, maxPanY)
            targetPanY = panY
            springPanY = springY.coerceIn(-maxPanY, maxPanY)
        } else {
            springPanY = Float.NaN
            targetPanY = request.panY ?: (targetPanY + getStickPan(input.stickY, dt) - input.dragFractionY * height)
            targetPanY = targetPanY.coerceIn(-maxPanY, maxPanY)
            panY = if (input.isTouching && request.panY == null) targetPanY else approach(panY, targetPanY, PAN_SECONDS, dt, PAN_SNAP)
        }
        pan = pan.clampPan(showWidth, frameWidth, zoom)
        panY = panY.coerceIn(-maxPanY, maxPanY)
        holdPanToFrame(frameWidth, width, frameHeight, height)

        val x = placeInFrame(frameWidth, width, pan, frameOffsetX)
        val y = placeInFrame(frameHeight, height, panY, frameOffsetY)
        return getWindow(showWidth, frameWidth, x, width, frameHeight, y, height)
    }

    /** Starts the player's zoom at [zoom], the step remembered for the game, clamped once the frame is known. */
    fun setPlayerZoom(zoom: Float) {
        targetZoom = zoom.coerceAtLeast(1f)
        keptZoom = targetZoom
    }

    /** The player's zoom without pull-ins; the core's render width follows it, so a pull-in never resizes. */
    val playerZoom: Float get() = targetZoom

    /** The zoom shown on the last frame (1 while pulled in); it eases toward the player's zoom. */
    val shownZoom: Float get() = zoom

    /** The pan shown on the last frame, in DS pixels from the middle of the game's screen: where a frame drawn around the camera goes. */
    val shownPan: Float get() = pan
    val shownPanY: Float get() = panY

    /** Where the pan is on its way to, for a frame that has to be asked for ahead. */
    val headingPan: Float get() = if (springPan.isNaN()) targetPan else springPan
    val headingPanY: Float get() = if (springPanY.isNaN()) targetPanY else springPanY

    private val isFrameOffCenter get() = frameOffsetX != 0 || frameOffsetY != 0

    /** The zoom the last hotkey press picked, once, or null if none since the last call. */
    fun takePickedZoom(): Float? {
        return pickedZoom.also { pickedZoom = null }
    }

    private fun resetPan() {
        pan = 0f
        targetPan = 0f
        panY = 0f
        targetPanY = 0f
        springPan = Float.NaN
        springPanY = Float.NaN
    }

    // The widest zoom whose columns, and rows if the core draws them for the camera, the frame has
    private fun getFrameZoom(showWidth: Int, frameWidth: Int, frameHeight: Int): Float {
        val columnsZoom = frameWidth / showWidth.toFloat()
        // A DS frame drawn for looking around can have the columns of a wider zoom without its rows
        val hasRowsForZoom = lookLimits == null || frameHeight >= screen.height + 2 * MAX_WIDE_VIEW_MARGIN
        return if (!screen.isDrawnAroundCamera && hasRowsForZoom) columnsZoom else max(1f, minOf(columnsZoom, frameHeight / showHeight.toFloat()))
    }

    // How far the view may go off center: within the frame, up to the [look]'s end, or by a whole view where the core draws the frame around the camera
    private fun getPanLimit(showWidth: Int, frameWidth: Int, zoom: Float, look: Int?): Float {
        return when {
            screen.isDrawnAroundCamera -> max(showWidth * zoom, screen.width.toFloat())
            look != null -> max(0f, screen.width / 2f + look - showWidth * zoom / 2f)
            else -> getMaxPan(showWidth, frameWidth, zoom)
        }
    }

    private fun getPanLimitY(frameHeight: Int, zoom: Float): Float {
        val look = lookLimits?.rows
        return when {
            screen.isDrawnAroundCamera -> max(showHeight * zoom, screen.height.toFloat())
            look != null -> max(0f, screen.height / 2f + look - showHeight * zoom / 2f)
            else -> getMaxPanY(frameHeight, zoom, showHeight)
        }
    }

    private fun Float.clampPan(showWidth: Int, frameWidth: Int, zoom: Float): Float {
        return coerceIn(-getPanLimit(showWidth, frameWidth, zoom, lookLimits?.left), getPanLimit(showWidth, frameWidth, zoom, lookLimits?.right))
    }

    // While the frame with the room for the pan is on its way it waits at this one's edge, so it eases on from there
    private fun holdPanToFrame(frameWidth: Int, width: Float, frameHeight: Int, height: Float) {
        if (lookLimits != null) {
            val roomX = (frameWidth - width) / 2f
            val roomY = (frameHeight - height) / 2f
            pan = pan.coerceIn(frameOffsetX - roomX, frameOffsetX + roomX)
            panY = panY.coerceIn(frameOffsetY - roomY, frameOffsetY + roomY)
        }
    }

    // A frame no wider than the layout is drawn without a camera, but a GBA game's drawn off center has to say where its screen is
    private fun getWholeFrameWindow(frameWidth: Int, frameMargin: Int): WideWindow? {
        if (!screen.isDrawnAroundCamera || !isFrameOffCenter) {
            return null
        }
        val rows = screen.height + 2 * frameMargin.coerceAtLeast(0)
        return WideWindow(frameWidth, frameWidth, 0f, frameWidth.toFloat(), rows, 0f, rows.toFloat(), rows, screen, frameOffsetX, frameOffsetY)
    }

    // WideWindow.centered's numbers through the last window's reuse
    private fun getCenteredWindow(showWidth: Int, frameWidth: Int, frameHeight: Int): WideWindow {
        val rows = minOf(showHeight, frameHeight).toFloat()
        return getWindow(
            showWidth,
            frameWidth,
            placeInFrame(frameWidth, showWidth.toFloat(), 0f, frameOffsetX),
            showWidth.toFloat(),
            frameHeight,
            placeInFrame(frameHeight, rows, 0f, frameOffsetY),
            rows,
        )
    }

    // The last window again if it's the same, so a camera at rest allocates nothing
    private fun getWindow(showWidth: Int, frameWidth: Int, x: Float, width: Float, frameHeight: Int, y: Float, height: Float): WideWindow {
        val last = lastWindow
        if (last != null && last.showWidth == showWidth && last.frameWidth == frameWidth && last.x == x && last.width == width &&
            last.frameHeight == frameHeight && last.y == y && last.height == height && last.showHeight == showHeight && last.screen == screen &&
            last.frameOffsetX == frameOffsetX && last.frameOffsetY == frameOffsetY) {
            return last
        }
        return WideWindow(showWidth, frameWidth, x, width, frameHeight, y, height, showHeight, screen, frameOffsetX, frameOffsetY).also { lastWindow = it }
    }

    /** Back to 1x in the middle, for a camera that is off or a new session. */
    fun reset() {
        pickedZoom = null
        targetZoom = 1f
        keptZoom = 1f
        zoom = 1f
        resetPan()
        freeSeconds = 0f
        isCloseWanted = true
        closeFreeSeconds = 0f
        isAfterFade = false
        afterFadeTextSeconds = 0f
        tweenTarget = Float.NaN
        lastKnownScene = GameScene.UNKNOWN
    }

    companion object {
        // Zoom steps of the Camera Zoom hotkey, in zoom factor; the widest zoom is a step of its own when the range doesn't end on one
        const val ZOOM_STEP = 0.25f
        // Right stick: dead zone, and DS pixels per second at full tilt
        const val STICK_DEAD_ZONE = 0.2f
        const val PAN_SPEED = 300f
        // Easing time constants for the shown zoom and pan, and for the pan drifting back to the middle while the player moves.
        const val ZOOM_SECONDS = 0.12f
        const val PAN_SECONDS = 0.08f
        const val RETURN_SECONDS = 0.5f
        // How long a frame has to stay free of the things that hold 1x before the player's zoom comes back
        const val RESUME_SECONDS = 0.25f
        // Fewer top-screen lines with 3D wings than this holds 1x
        const val MIN_WING_LINES = 1
        // Known games, after PokeDaisy's WideCamera.kt: zoom easing, look-around springs, keep distance, return delay.
        const val PULL_IN_SECONDS = 0.42f
        const val ZOOM_OUT_SECONDS = 0.65f
        const val LOOK_SECONDS = 0.12f
        const val WALK_RETURN_SECONDS = 0.18f
        const val PLAYER_KEEP = 28f
        const val CLOSE_RETURN_SECONDS = 0.5f
        // Ours: how long TEXT straight after a fade decides nothing (an HG/SS building exit reads as TEXT for about 0.8 s)
        const val AFTER_FADE_TEXT_SECONDS = 1.5f
        // A longer gap (a pause, a stall) counts as this, so the camera doesn't jump
        const val MAX_DELTA_SECONDS = 0.1f
        // How close the shown zoom (in zoom factor) and pan (in DS pixels) get before they land on their targets
        private const val ZOOM_SNAP = 0.001f
        private const val PAN_SNAP = 0.01f

        /** The zoom a Camera Zoom press goes to from [zoom]: the next step up, or 1x from the widest view. */
        fun cycleZoom(zoom: Float, maxZoom: Float): Float {
            if (zoom >= maxZoom - 1e-3f) {
                return 1f
            }
            // The next multiple of ZOOM_STEP above it, at most the widest view
            return ((floor(zoom / ZOOM_STEP + 1e-3f) + 1f) * ZOOM_STEP).coerceIn(1f, maxZoom)
        }

        /** The widest zoom for a layout [showWidth] wide: [maxWidth], or the frame's width when that is 0. */
        fun getMaxZoom(showWidth: Int, frameWidth: Int, maxWidth: Int): Float {
            if (showWidth <= 0) {
                return 1f
            }
            return (if (maxWidth > 0) maxWidth else frameWidth) / showWidth.toFloat()
        }

        /** The zoom the core renders for: the next hotkey step at or above [zoom], so a pinch resizes only across steps. */
        fun getRenderZoom(zoom: Float, maxZoom: Float): Float {
            // Less a hundredth of a step, so a zoom a float error past a step isn't rounded up to the next one
            val step = ceil(zoom / ZOOM_STEP - 0.01f) * ZOOM_STEP
            return step.coerceIn(1f, max(1f, maxZoom))
        }

        /** How far a window at [zoom] can sit off center in a [frameWidth]-wide frame. */
        fun getMaxPan(showWidth: Int, frameWidth: Int, zoom: Float): Float {
            return ((frameWidth - showWidth * zoom) / 2f).coerceAtLeast(0f)
        }

        /** How far a window at [zoom] of [showHeight] rows can sit off center vertically in a [frameHeight]-tall frame. */
        fun getMaxPanY(frameHeight: Int, zoom: Float, showHeight: Int = SCREEN_HEIGHT): Float {
            return ((frameHeight - showHeight * zoom) / 2f).coerceAtLeast(0f)
        }

        /** The rows a window at [zoom] of [showHeight] rows shows: as many as keep the pixel shape, at most the frame's. */
        fun getWindowHeight(frameHeight: Int, zoom: Float, showHeight: Int = SCREEN_HEIGHT): Float {
            return (showHeight * zoom).coerceAtMost(frameHeight.toFloat())
        }

        // Where a window [shown] wide goes in a frame drawn at [frameOffset]: at the frame's edge while the camera is ahead of what's drawn
        private fun placeInFrame(frameSize: Int, shown: Float, pan: Float, frameOffset: Int): Float {
            return ((frameSize - shown) / 2f + pan - frameOffset).coerceIn(0f, frameSize - shown)
        }

        // DS pixels the stick moves the pan by over dt, 0 inside the dead zone
        private fun getStickPan(stick: Float, dt: Float): Float {
            return getStickStrength(stick) * PAN_SPEED * dt
        }

        // The stick past the dead zone, -1 to 1
        private fun getStickStrength(stick: Float): Float {
            if (abs(stick) <= STICK_DEAD_ZONE) {
                return 0f
            }
            val strength = (abs(stick) - STICK_DEAD_ZONE) / (1f - STICK_DEAD_ZONE)
            return sign(stick) * strength.coerceAtMost(1f)
        }

        // PokeDaisy's spring: [current] pulled toward [target] with time constant [seconds], landing on it within 0.05 DS pixels.
        private fun spring(current: Float, target: Float, dt: Float, seconds: Float): Float {
            val next = current + (target - current) * (1f - exp(-dt / seconds))
            return if (abs(next - target) < 0.05f) target else next
        }

        private fun smoothstep(p: Float) = p * p * (3f - 2f * p)

        // The pan drifted toward the middle by [factor], landing exactly on it so the picture matches no camera.
        private fun returnToCenter(pan: Float, factor: Float): Float {
            if (factor == 1f) {
                return pan
            }
            val next = pan * factor
            return if (abs(next) < 0.01f) 0f else next
        }

        /** [current] eased toward [target] with time constant [seconds] over [dt], snapping within [snap]. */
        private fun approach(current: Float, target: Float, seconds: Float, dt: Float, snap: Float): Float {
            val next = current + (target - current) * (1f - exp(-dt / seconds))
            return if (abs(target - next) < snap) target else next
        }
    }
}
