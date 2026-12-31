package me.magnum.melonds.ui.emulator.companion

import kotlin.math.min
import kotlin.math.roundToInt

/** A rectangle in view pixels. */
internal data class CompanionArea(val left: Int, val top: Int, val right: Int, val bottom: Int) {
    val width get() = right - left
    val height get() = bottom - top
    val centerX get() = (left + right) / 2f
    val centerY get() = (top + bottom) / 2f

    fun inset(by: Int) = CompanionArea(left + by, top + by, right - by, bottom - by)

    /** The same size, moved by as much to the right as down. */
    fun shift(by: Int) = CompanionArea(left + by, top + by, right + by, bottom + by)
}

/** Where the companion's parts are in a view, as its CompanionPainter has them; what is on the screens grows with [unit]. */
internal class CompanionLayout(
    val unit: Float,
    /** The frame around the open screen. */
    val mainPanel: CompanionArea,
    val boxesPanel: CompanionArea,
    /** A MapScreen's map. */
    val map: CompanionArea,
    /** A GridScreen's card and cells. */
    val grid: CompanionArea,
    /** From the view's edges to the grid, in units. */
    val gridInset: Float,
    val boxes: List<CompanionArea>,
) {
    /** Device pixels for each pixel of the font. */
    val fontPixel = (unit * FONT_PIXEL).roundToInt().coerceAtLeast(1)

    fun px(units: Float) = (units * unit).roundToInt()

    /** The index of the box at a touch, each with the panel around it; null above the panel. */
    fun findBox(x: Float, y: Float): Int? {
        if (y < boxesPanel.top) {
            return null
        }
        return (1 until boxes.size).lastOrNull { x >= (boxes[it - 1].right + boxes[it].left) / 2f } ?: 0
    }

    companion object {
        private const val MIN_WIDTH = 320f
        private const val MIN_HEIGHT = 240f
        private const val FONT_PIXEL = 0.8f

        /** The unit that makes a view of this size at least 320x240 of them. */
        fun getUnit(width: Int, height: Int) = min(width.coerceAtLeast(1) / MIN_WIDTH, height.coerceAtLeast(1) / MIN_HEIGHT)
    }
}
