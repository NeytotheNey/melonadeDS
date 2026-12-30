package me.magnum.melonds.domain.model.layout

import me.magnum.melonds.domain.model.GBA_SCREEN_HEIGHT
import me.magnum.melonds.domain.model.GBA_SCREEN_WIDTH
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

/** How a one-screen frame of [screenHeight] rows and [frameMargin] more above and below is drawn in the layout's top screen [rect]: all of it, or [wideWindow]. */
fun getOneScreenDrawing(rect: Rect?, frameWidth: Int, screenHeight: Int, frameMargin: Int = 0, wideWindow: WideWindow? = null): ScreensDrawing {
    val screen = rect?.let {
        val window = wideWindow?.takeIf { window -> window.fits(frameWidth) }
        val drawing = if (window != null) {
            getWindowedScreenDrawing(getExpandedRect(it, window.showWidth, window.showHeight), window)
        } else {
            getWholeFrameDrawing(it, frameWidth, screenHeight, frameMargin.coerceAtLeast(0))
        }
        // The Lua drawings are the DS top screen's, of which the game's own screen shows the first columns and rows
        val shownU = GBA_SCREEN_WIDTH / SCREEN_WIDTH.toFloat()
        val shownV = (screenHeight / SCREEN_HEIGHT.toFloat()).coerceIn(0f, 1f)
        val overlay = drawing.overlay
        drawing.copy(
            overlay = overlay.copy(leftU = overlay.leftU * shownU, rightU = overlay.rightU * shownU, topV = overlay.topV * shownV, bottomV = overlay.bottomV * shownV),
        )
    }
    return ScreensDrawing(screen, null)
}

// A one-screen frame without a camera's window, with the game's own screen in its middle
private fun getWholeFrameDrawing(rect: Rect, frameWidth: Int, screenHeight: Int, frameMargin: Int): ScreenDrawing {
    val frameHeight = (screenHeight + 2 * frameMargin).coerceAtLeast(1)
    val drawRect = getExpandedRect(rect, frameWidth, frameHeight)
    val nativeRect = buildCenteredRect(
        drawRect.x + drawRect.width / 2f,
        drawRect.y + drawRect.height * frameMargin / frameHeight.toFloat(),
        drawRect.width * GBA_SCREEN_WIDTH / frameWidth.toFloat(),
        drawRect.height * screenHeight / frameHeight.toFloat(),
    )
    return ScreenDrawing(drawRect, nativeRect, 0f, 1f, topRow = 0f, bottomRow = frameHeight.toFloat())
}

// EXPAND's view has the box's shape to an even number of columns or rows, and nearly 2 rows too many in a view 240 wide leave nearly 3 columns
private const val MAX_STRETCHED_PIXELS = 3f

/** Where [columns] x [rows] of a GBA game go in [rect]: letterboxed, or for EXPAND all of it when at most [MAX_STRETCHED_PIXELS] are missing. */
private fun getExpandedRect(rect: Rect, columns: Int, rows: Int): Rect {
    val isExpanded = columns > GBA_SCREEN_WIDTH || rows > GBA_SCREEN_HEIGHT
    val scale = minOf(rect.width / columns.toFloat(), rect.height / rows.toFloat())
    val stretched = MAX_STRETCHED_PIXELS * scale
    val fillsRect = rect.width - columns * scale <= stretched && rect.height - rows * scale <= stretched
    return if (isExpanded && fillsRect) rect else getLetterboxedRect(rect, columns / rows.toFloat())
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
    val window = wideWindow?.takeIf { it.fits(frameWidth) }
    // The DS top screen's native rows, which a screen shows without a window
    val topScreenRows = (frameMargin.coerceAtLeast(0) - (window?.frameOffsetY ?: 0)).toFloat()

    val wideScreen = wideScreenRect?.let {
        if (window != null) {
            val rect = getWideScreenDrawRect(it, narrowScreenRect, window.showWidth, isWideLayout, surfaceWidth)
            // The bottom screen has no margin, so swapped (the camera keeps 1x then) it shows all its rows
            val rowWindow = if (areScreensSwapped && window.frameHeight != SCREEN_HEIGHT) {
                window.copy(frameHeight = SCREEN_HEIGHT, y = 0f, height = SCREEN_HEIGHT.toFloat(), frameOffsetY = 0)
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
        val wideWidth = frameWidth.coerceAtLeast(SCREEN_WIDTH)
        // The narrow screen's columns are the native ones, off the frame's middle where the camera looks around
        val leftU = (wideWidth - SCREEN_WIDTH - 2 * (window?.frameOffsetX ?: 0)) / (2f * wideWidth)
        val rightU = if (window == null || window.frameOffsetX == 0) 1f - leftU else leftU + SCREEN_WIDTH / wideWidth.toFloat()
        val firstRow = if (areScreensSwapped) topScreenRows else 0f
        ScreenDrawing(drawRect, drawRect, leftU, rightU, topRow = firstRow, bottomRow = firstRow + SCREEN_HEIGHT)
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
    val nativeColumns = window.screen.width
    val nativeRows = window.screen.height
    val frameWidth = window.frameWidth.toFloat()
    val windowWidth = window.width.coerceIn(1f, frameWidth)
    val windowX = window.x.coerceIn(0f, frameWidth - windowWidth)
    val frameHeight = window.frameHeight.coerceAtLeast(nativeRows).toFloat()
    val windowHeight = window.height.coerceIn(1f, frameHeight)
    val windowY = window.y.coerceIn(0f, frameHeight - windowHeight)
    // At the game's pixel shape the rect's height shows showHeight * zoom rows, so fewer rows than that leave bars above and below
    val pictureHeight = rect.height * minOf(1f, (windowHeight / window.showHeight) * (window.showWidth / windowWidth))
    val drawRect = buildCenteredRect(rect.x + rect.width / 2f, rect.y + (rect.height - pictureHeight) / 2f, rect.width.toFloat(), pictureHeight)

    val pixelsPerColumn = drawRect.width / windowWidth
    val nativeLeft = drawRect.x + (window.nativeLeft - windowX) * pixelsPerColumn
    val nativeRight = nativeLeft + nativeColumns * pixelsPerColumn
    // The native rows as fractions of the window's, so a window of just those (no margin, or 1x) lands on the picture's edges exactly
    val firstNativeRow = window.nativeTop
    val nativeTop = drawRect.y + drawRect.height * ((firstNativeRow - windowY) / windowHeight)
    val nativeBottom = drawRect.y + drawRect.height * ((firstNativeRow + nativeRows - windowY) / windowHeight)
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
    val heightAt1x = rect.height * nativeRows / window.showHeight.toFloat()
    val nativeRectAt1x = buildCenteredRect(
        rect.x + rect.width / 2f,
        rect.y + (rect.height - heightAt1x) / 2f,
        rect.width * nativeColumns / window.showWidth.toFloat(),
        heightAt1x,
    )
    return ScreenDrawing(
        drawRect,
        nativeRect,
        windowX / frameWidth,
        (windowX + windowWidth) / frameWidth,
        overlay,
        nativeRectAt1x,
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
