package me.magnum.melonds.common.opengl

import me.magnum.melonds.domain.model.SCREEN_GAP
import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import me.magnum.melonds.domain.model.camera.WideWindow
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import kotlin.math.ceil
import kotlin.math.floor

// How many texels past the texel it samples a screen shader reads: one, and one more for a sample on a screen's edge
private const val SCREEN_SHADER_REACH = 2
// The same for a filter's pre-pass at scale 1: FXAA's 4, and one more for the linear filter
private const val FILTER_PASS_REACH = 5
// The most rows and columns the sun shadow's blur reads to each side (SunShaders' SUN_MAX_SOFTNESS)
private const val SUN_MAX_SOFTNESS = 8
// The DS pixels drawn around the camera's window, which the right stick (WideCamera.PAN_SPEED) moves 5 of while a 60 fps frame shows
private const val WINDOW_SLACK = 6

/** A part of a pass's target in texels, right and bottom left out. */
internal class PassRegion {
    var left = 0
        private set
    var top = 0
        private set
    var right = 0
        private set
    var bottom = 0
        private set
    val width get() = right - left
    val height get() = bottom - top
    val texels get() = width.toLong() * height

    /** The given part, kept within a [targetWidth] x [targetHeight] target. */
    fun set(left: Int, top: Int, right: Int, bottom: Int, targetWidth: Int, targetHeight: Int) {
        this.left = left.coerceIn(0, targetWidth)
        this.top = top.coerceIn(0, targetHeight)
        this.right = right.coerceIn(this.left, targetWidth)
        this.bottom = bottom.coerceIn(this.top, targetHeight)
    }

    /** [region] with what a pass that reads [columns] and [rows] around its texels needs, no farther than the [targetWidth] and the top screen's [screenRows]. */
    fun setGrown(region: PassRegion, columns: Int, rows: Int, targetWidth: Int, screenRows: Int) {
        val end = maxOf(region.bottom, minOf(region.bottom + rows, screenRows))
        set(region.left - columns, region.top - rows, region.right + columns, end, targetWidth, end)
    }
}

/** What each pass of a frame with Lua effects has to draw, worked out from the screen draw back to the first pass; GL thread only. */
internal class PassRegions {
    /** What the screen draw reads of the top screen: the last passes. */
    val output = PassRegion()
    /** What the depth of field's vertical pass reads: its horizontal one. */
    val blurRows = PassRegion()
    /** What the depth of field reads, or the output without one: the shading and the sun shadows, and the blur's radius. */
    val color = PassRegion()
    /** The filter's own passes: what the first effect reads, and what the screen draw reads of the bottom screen. */
    val filterTop = PassRegion()
    val filterBottom = PassRegion()
    /** The sun shadow's passes in DS pixels: the mask the apply pass reads, the blur's horizontal pass and the march. */
    val sunMask = PassRegion()
    val sunBlurRows = PassRegion()
    val sunMarch = PassRegion()

    // The top screen's part that the last update's regions are for, and the one that shows now, in the frame's columns and rows
    private val drawnPart = PassRegion()
    private val shownPart = PassRegion()

    // The frame's shown guard as the screens' quads take it, made again only when it changes
    private var coercedGuard = FrameGuard.NONE
    private var guardOfFrame = FrameGuard.NONE
    private var guardFrameWidth = 0
    private var guardFrameMargin = 0

    /** Works out all but the sun's for [width] x [height] targets; [isTopScreenWhole] is for effects with a wider reach than the depth of field's [blurRadius] in DS pixels. */
    fun update(frame: PresentFrameWrapper, width: Int, height: Int, isBottomScreenWide: Boolean, isTopScreenWhole: Boolean, blurRadius: Float, filterPasses: Int) {
        val screenRows = height * frame.topScreenHeight / frame.frameHeight
        val isDrawnWhole = isTopScreenWhole || frame.isOneScreen
        setShownPart(drawnPart, frame, if (isDrawnWhole) null else frame.wideWindow, WINDOW_SLACK)
        setScreens(frame, width, height, isBottomScreenWide, isDrawnWhole)
        // The farthest tap is the radius away, and the linear filter reads one texel more
        val reach = if (blurRadius > 0f) ceil(blurRadius * height / frame.frameHeight).toInt().coerceAtMost(width + height) + 1 else 0
        blurRows.setGrown(output, 0, reach, width, screenRows)
        color.setGrown(blurRows, reach, 0, width, screenRows)
        val filterReach = filterPasses * FILTER_PASS_REACH
        filterTop.setGrown(color, filterReach, filterReach, width, screenRows)
        filterBottom.setGrown(filterBottom, filterReach, 0, width, height)
    }

    /** Whether the last [update]'s regions still have all that the same [frame] shows, as the camera's window moves on when it's presented again. */
    fun covers(frame: PresentFrameWrapper): Boolean {
        setShownPart(shownPart, frame, frame.wideWindow, 0)
        return shownPart.left >= drawnPart.left && shownPart.top >= drawnPart.top && shownPart.right <= drawnPart.right && shownPart.bottom <= drawnPart.bottom
    }

    /** Works out the sun shadow's, after [update] for the same targets. */
    fun updateSun(frame: PresentFrameWrapper, width: Int, height: Int, softness: Float) {
        val dsWidth = frame.topScreenWidth
        val dsHeight = frame.topScreenHeight
        // The apply pass reads the two DS pixels on each axis that are around its own
        sunMask.set(
            color.left * dsWidth / width - 1,
            color.top * frame.frameHeight / height - 1,
            ceilDiv(color.right * dsWidth, width) + 1,
            ceilDiv(color.bottom * frame.frameHeight, height) + 1,
            dsWidth, dsHeight,
        )
        val reach = softness.toInt().coerceIn(0, SUN_MAX_SOFTNESS)
        sunBlurRows.setGrown(sunMask, 0, reach, dsWidth, dsHeight)
        sunMarch.setGrown(sunBlurRows, reach, 0, dsWidth, dsHeight)
    }

    // The top screen without the guard band, or the window's part of it with the slack around it, as getScreensDrawing takes it
    private fun setShownPart(region: PassRegion, frame: PresentFrameWrapper, window: WideWindow?, slack: Int) {
        val guard = shownGuard(frame)
        val frameWidth = frame.topScreenWidth
        val frameRows = frame.topScreenHeight
        region.set(guard.left, guard.top, frameWidth - guard.right, frameRows - guard.bottom, frameWidth, frameRows)
        if (window == null || !window.fits(region.width)) {
            return
        }
        // A window past an edge is shown at that edge
        val left = floor(minOf(window.x, region.width - window.width)).toInt() - slack
        val top = floor(minOf(window.y, region.height - window.height)).toInt() - slack
        val right = ceil(maxOf(window.x, 0f) + window.width).toInt() + slack
        val bottom = ceil(maxOf(window.y, 0f) + window.height).toInt() + slack
        region.set(
            maxOf(guard.left + left, region.left), maxOf(guard.top + top, region.top), minOf(guard.left + right, region.right),
            minOf(guard.top + bottom, region.bottom), frameWidth, frameRows,
        )
    }

    // output and filterBottom from drawnPart and the columns and rows of the narrow screen's quad (getScreensDrawing), with the screen shader's reach
    private fun setScreens(frame: PresentFrameWrapper, width: Int, height: Int, isBottomScreenWide: Boolean, isTopScreenWhole: Boolean) {
        val frameWidth = frame.topScreenWidth
        // The narrow screen's columns: the native ones, or the middle of what's shown without the camera's window
        val middleLeft = shownGuard(frame).nativeLeft(frameWidth)
        val narrowLeft = floor(minOf(frame.nativeLeft, middleLeft)).toInt()
        val narrowRight = ceil(maxOf(frame.nativeLeft, middleLeft)).toInt() + SCREEN_WIDTH

        if (isTopScreenWhole) {
            setScreen(output, 0, 0, frameWidth, frame.topScreenHeight, frame, width, height)
        } else if (isBottomScreenWide) {
            // The camera can have taken the native screen past what's shown
            val nativeTop = floor(frame.nativeTop).toInt()
            setScreen(
                output, minOf(drawnPart.left, narrowLeft), minOf(drawnPart.top, nativeTop), maxOf(drawnPart.right, narrowRight),
                maxOf(drawnPart.bottom, nativeTop + SCREEN_HEIGHT), frame, width, height,
            )
        } else {
            setScreen(output, drawnPart.left, drawnPart.top, drawnPart.right, drawnPart.bottom, frame, width, height)
        }
        val bottomLeft = if (isBottomScreenWide) minOf(drawnPart.left, narrowLeft) else narrowLeft
        val bottomRight = if (isBottomScreenWide) maxOf(drawnPart.right, narrowRight) else narrowRight
        setScreen(filterBottom, bottomLeft, frame.topScreenHeight + SCREEN_GAP, bottomRight, frame.frameHeight, frame, width, height)
    }

    private fun setScreen(region: PassRegion, left: Int, top: Int, right: Int, bottom: Int, frame: PresentFrameWrapper, width: Int, height: Int) {
        // A screen that's off the frame shows the frame's edge column
        val firstColumn = left.coerceIn(0, frame.topScreenWidth - 1)
        val endColumn = right.coerceIn(1, frame.topScreenWidth)
        region.set(
            firstColumn * width / frame.topScreenWidth - SCREEN_SHADER_REACH,
            top.coerceAtLeast(0) * height / frame.frameHeight - SCREEN_SHADER_REACH,
            ceilDiv(endColumn * width, frame.topScreenWidth) + SCREEN_SHADER_REACH,
            ceilDiv(bottom * height, frame.frameHeight) + SCREEN_SHADER_REACH,
            width, height,
        )
    }

    private fun shownGuard(frame: PresentFrameWrapper): FrameGuard {
        if (frame.topScreenGuard != guardOfFrame || frame.topScreenWidth != guardFrameWidth || frame.topScreenMargin != guardFrameMargin) {
            guardOfFrame = frame.topScreenGuard
            guardFrameWidth = frame.topScreenWidth
            guardFrameMargin = frame.topScreenMargin
            coercedGuard = guardOfFrame.coercedTo(guardFrameWidth, guardFrameMargin)
        }
        return coercedGuard
    }

    private fun ceilDiv(value: Int, divisor: Int) = (value + divisor - 1) / divisor
}
