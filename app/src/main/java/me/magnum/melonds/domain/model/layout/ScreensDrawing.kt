package me.magnum.melonds.domain.model.layout

import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import me.magnum.melonds.domain.model.camera.WideWindow
import me.magnum.melonds.domain.model.consoleAspectRatio
import me.magnum.melonds.domain.model.render.FrameGuard

/** Where a screen's Lua drawings go in surface pixels, and the part of the screen's columns and rows that shows. */
data class OverlayDrawing(
    val left: Float,
    val top: Float,
    val right: Float,
    val bottom: Float,
    val leftU: Float = 0f,
    val rightU: Float = 1f,
    val topV: Float = 0f,
    val bottomV: Float = 1f,
) {
    constructor(rect: Rect) : this(rect.x.toFloat(), rect.y.toFloat(), rect.right.toFloat(), rect.bottom.toFloat())
}

/** How one DS screen is drawn from the frame: draw rect, native rect, visible u range and row range. */
data class ScreenDrawing(
    val drawRect: Rect,
    val nativeRect: Rect,
    val leftU: Float,
    val rightU: Float,
    val overlay: OverlayDrawing = OverlayDrawing(nativeRect),
    val nativeRectAt1x: Rect = nativeRect,
    val topRow: Float = 0f,
    val bottomRow: Float = SCREEN_HEIGHT.toFloat(),
)

/** How the DS screens are drawn, or null for a screen the layout doesn't show. */
data class ScreensDrawing(val topScreen: ScreenDrawing?, val bottomScreen: ScreenDrawing?) {
    /** Where touches go on the bottom screen, or null if the layout doesn't show it. */
    val touchScreenRect get() = bottomScreen?.nativeRect
}

/** How DSRenderer and TouchscreenInputHandler draw both screens from a [frameWidth]-wide frame. */
fun getScreensDrawing(
    topScreenRect: Rect?,
    bottomScreenRect: Rect?,
    frameWidth: Int,
    isWideLayout: Boolean,
    areScreensSwapped: Boolean,
    surfaceWidth: Float,
    wideWindow: WideWindow? = null,
    frameMargin: Int = 0,
    frameGuard: FrameGuard = FrameGuard.NONE,
): ScreensDrawing {
    // MelonInstance keeps the guard within the frame already; kept there here too, so a bad one can't turn the shown frame inside out
    val guard = frameGuard.coercedTo(frameWidth, frameMargin)
    val shownWidth = guard.shownWidth(frameWidth)
    val shown = getShownScreensDrawing(
        topScreenRect, bottomScreenRect, shownWidth, isWideLayout, areScreensSwapped, surfaceWidth, wideWindow, guard.shownMargin(frameMargin),
    )
    if (guard == FrameGuard.NONE) {
        return shown
    }

    // The shown frame sits left-guard columns and top-guard rows into the frame.
    fun toFrameU(u: Float) = (guard.left + u * shownWidth) / frameWidth
    fun inFrame(screen: ScreenDrawing?, rowOffset: Float) = screen?.copy(
        leftU = toFrameU(screen.leftU),
        rightU = toFrameU(screen.rightU),
        topRow = screen.topRow + rowOffset,
        bottomRow = screen.bottomRow + rowOffset,
    )
    return ScreensDrawing(inFrame(shown.topScreen, guard.top.toFloat()), inFrame(shown.bottomScreen, 0f))
}

/** How a one-screen frame of [frameWidth] x [frameHeight] is drawn: all of it at its own shape in the layout's top screen [rect]. */
fun getOneScreenDrawing(rect: Rect?, frameWidth: Int, frameHeight: Int): ScreensDrawing {
    val screen = rect?.let {
        val drawRect = getLetterboxedRect(it, frameWidth / frameHeight.coerceAtLeast(1).toFloat())
        // The Lua drawings are the DS top screen's, of which the frame's own size in DS pixels shows
        val overlay = OverlayDrawing(drawRect).copy(
            rightU = (frameWidth / SCREEN_WIDTH.toFloat()).coerceIn(0f, 1f),
            bottomV = (frameHeight / SCREEN_HEIGHT.toFloat()).coerceIn(0f, 1f),
        )
        ScreenDrawing(drawRect, drawRect, 0f, 1f, overlay = overlay, topRow = 0f, bottomRow = frameHeight.toFloat())
    }
    return ScreensDrawing(screen, null)
}

// getScreensDrawing for a frame without a guard band: the shown one
private fun getShownScreensDrawing(
    topScreenRect: Rect?,
    bottomScreenRect: Rect?,
    frameWidth: Int,
    isWideLayout: Boolean,
    areScreensSwapped: Boolean,
    surfaceWidth: Float,
    wideWindow: WideWindow?,
    frameMargin: Int,
): ScreensDrawing {
    val (wideScreenRect, narrowScreenRect) = if (areScreensSwapped) bottomScreenRect to topScreenRect else topScreenRect to bottomScreenRect
    // A window for another frame width (one presented before a width change) is left out
    val window = wideWindow?.takeIf { it.frameWidth == frameWidth && it.showWidth in (SCREEN_WIDTH + 1) until frameWidth }
    // The DS top screen's native rows, which a screen shows without a window
    val topScreenRows = frameMargin.coerceAtLeast(0).toFloat()

    val wideScreen = wideScreenRect?.let {
        if (window != null) {
            val rect = getWideScreenDrawRect(it, narrowScreenRect, window.showWidth, isWideLayout, surfaceWidth)
            // The bottom screen has no margin, so swapped (the camera keeps 1x then) it shows all its rows
            val rowWindow = if (areScreensSwapped && window.frameHeight != SCREEN_HEIGHT) {
                window.copy(frameHeight = SCREEN_HEIGHT, y = 0f, height = SCREEN_HEIGHT.toFloat())
            } else {
                window
            }
            return@let getWindowedScreenDrawing(rect, rowWindow)
        }
        val drawRect = getWideScreenDrawRect(it, narrowScreenRect, frameWidth, isWideLayout, surfaceWidth)
        val firstRow = if (areScreensSwapped) 0f else topScreenRows
        ScreenDrawing(drawRect, getNativeScreenRect(drawRect, frameWidth), 0f, 1f, topRow = firstRow, bottomRow = firstRow + SCREEN_HEIGHT)
    }
    val narrowScreen = narrowScreenRect?.let {
        val drawRect = if (isWideLayout && areScreensSwapped) getLetterboxedRect(it, consoleAspectRatio) else it
        val leftU = (frameWidth.coerceAtLeast(SCREEN_WIDTH) - SCREEN_WIDTH) / (2f * frameWidth.coerceAtLeast(SCREEN_WIDTH))
        val firstRow = if (areScreensSwapped) topScreenRows else 0f
        ScreenDrawing(drawRect, drawRect, leftU, 1f - leftU, topRow = firstRow, bottomRow = firstRow + SCREEN_HEIGHT)
    }

    return if (areScreensSwapped) ScreensDrawing(narrowScreen, wideScreen) else ScreensDrawing(wideScreen, narrowScreen)
}

/** Draw rect of the top-slot screen: letterboxed in a wide layout, grown by [getWideTopScreenRect] otherwise. */
private fun getWideScreenDrawRect(rect: Rect, otherRect: Rect?, frameWidth: Int, isWideLayout: Boolean, surfaceWidth: Float): Rect {
    if (isWideLayout) {
        return getLetterboxedRect(rect, frameWidth.coerceAtLeast(SCREEN_WIDTH) / SCREEN_HEIGHT.toFloat())
    }
    if (frameWidth <= SCREEN_WIDTH) {
        return rect
    }

    return getWideTopScreenRect(rect, otherRect, frameWidth / SCREEN_HEIGHT.toFloat(), surfaceWidth)
}

/** How a screen shaped for [window]'s show width shows that window of its frame at [rect]. */
private fun getWindowedScreenDrawing(rect: Rect, window: WideWindow): ScreenDrawing {
    val frameWidth = window.frameWidth.toFloat()
    val windowWidth = window.width.coerceIn(1f, frameWidth)
    val windowX = window.x.coerceIn(0f, frameWidth - windowWidth)
    val frameHeight = window.frameHeight.coerceAtLeast(SCREEN_HEIGHT).toFloat()
    val windowHeight = window.height.coerceIn(1f, frameHeight)
    val windowY = window.y.coerceIn(0f, frameHeight - windowHeight)
    // At the DS's pixel shape the rect's height shows SCREEN_HEIGHT * zoom rows, so fewer rows than that leave bars above and below
    val pictureHeight = rect.height * minOf(1f, (windowHeight / SCREEN_HEIGHT) * (window.showWidth / windowWidth))
    val drawRect = buildCenteredRect(rect.x + rect.width / 2f, rect.y + (rect.height - pictureHeight) / 2f, rect.width.toFloat(), pictureHeight)

    val pixelsPerColumn = drawRect.width / windowWidth
    val nativeLeft = drawRect.x + ((frameWidth - SCREEN_WIDTH) / 2f - windowX) * pixelsPerColumn
    val nativeRight = nativeLeft + SCREEN_WIDTH * pixelsPerColumn
    // The native rows as fractions of the window's, so a window of just those (no margin, or 1x) lands on the picture's edges exactly
    val margin = (frameHeight - SCREEN_HEIGHT) / 2f
    val nativeTop = drawRect.y + drawRect.height * ((margin - windowY) / windowHeight)
    val nativeBottom = drawRect.y + drawRect.height * ((margin + SCREEN_HEIGHT - windowY) / windowHeight)
    val nativeRect = buildCenteredRect((nativeLeft + nativeRight) / 2f, nativeTop, nativeRight - nativeLeft, nativeBottom - nativeTop)

    val overlayLeft = nativeLeft.coerceIn(drawRect.x.toFloat(), drawRect.right.toFloat())
    val overlayRight = nativeRight.coerceIn(overlayLeft, drawRect.right.toFloat())
    val overlayTop = nativeTop.coerceIn(drawRect.y.toFloat(), drawRect.bottom.toFloat())
    val overlayBottom = nativeBottom.coerceIn(overlayTop, drawRect.bottom.toFloat())
    val overlay = OverlayDrawing(
        left = overlayLeft,
        top = overlayTop,
        right = overlayRight,
        bottom = overlayBottom,
        leftU = (overlayLeft - nativeLeft) / (nativeRight - nativeLeft),
        rightU = (overlayRight - nativeLeft) / (nativeRight - nativeLeft),
        topV = (overlayTop - nativeTop) / (nativeBottom - nativeTop),
        bottomV = (overlayBottom - nativeTop) / (nativeBottom - nativeTop),
    )
    return ScreenDrawing(
        drawRect,
        nativeRect,
        windowX / frameWidth,
        (windowX + windowWidth) / frameWidth,
        overlay,
        getNativeScreenRect(rect, window.showWidth),
        windowY,
        windowY + windowHeight,
    )
}

/** The middle SCREEN_WIDTH part of a screen [frameWidth] DS pixels wide, drawn at [drawRect]. */
private fun getNativeScreenRect(drawRect: Rect, frameWidth: Int): Rect {
    if (frameWidth <= SCREEN_WIDTH) {
        return drawRect
    }

    val nativeWidth = drawRect.width * SCREEN_WIDTH / frameWidth.toFloat()
    return buildCenteredRect(drawRect.x + drawRect.width / 2f, drawRect.y.toFloat(), nativeWidth, drawRect.height.toFloat())
}
