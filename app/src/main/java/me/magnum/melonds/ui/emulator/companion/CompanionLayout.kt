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
}

/** Where the companion's parts are in a view of this size, in units that make it at least 320x240. */
internal class CompanionLayout(width: Int, height: Int) {
    val unit = min(width.coerceAtLeast(1) / MIN_WIDTH, height.coerceAtLeast(1) / MIN_HEIGHT)
    private val unitsWide = width / unit
    private val unitsHigh = height / unit

    /** Device pixels for each pixel of the font. */
    val fontPixel = (unit * FONT_PIXEL).roundToInt().coerceAtLeast(1)

    /** The frame around the open screen. */
    val mainPanel = mainArea(PANEL_INSET, MAIN_PANEL_BOTTOM)
    val boxesPanel = area(PANEL_INSET, unitsHigh - BOXES_PANEL_TOP, unitsWide - PANEL_INSET, unitsHigh - PANEL_INSET)

    /** A MapScreen's map. */
    val map = mainArea(MAP_INSET, MAP_BOTTOM)

    /** A GridScreen's card and cells. */
    val grid = mainArea(GRID_INSET, GRID_BOTTOM)

    val boxes = List(BOXES) { index ->
        val boxWidth = (unitsWide - 2 * BOX_INSET - (BOXES - 1) * BOX_GAP) / BOXES
        val left = BOX_INSET + index * (boxWidth + BOX_GAP)
        area(left, unitsHigh - BOX_TOP, left + boxWidth, unitsHigh - BOX_BOTTOM)
    }

    fun px(units: Float) = (units * unit).roundToInt()

    /** The index of the box at a touch, each with the panel around it; null above the panel. */
    fun findBox(x: Float, y: Float): Int? {
        if (y < boxesPanel.top) {
            return null
        }
        return (1 until BOXES).lastOrNull { x >= (boxes[it - 1].right + boxes[it].left) / 2f } ?: 0
    }

    private fun mainArea(inset: Float, bottom: Float) = area(inset, inset, unitsWide - inset, unitsHigh - bottom)

    private fun area(left: Float, top: Float, right: Float, bottom: Float) = CompanionArea(px(left), px(top), px(right), px(bottom))

    companion object {
        /** From the view's edges to the grid, in units. */
        const val GRID_INSET = 12f

        // In units: the smallest size, then distances from the view's edges, those to a bottom or for the lower panel from the lower one
        private const val MIN_WIDTH = 320f
        private const val MIN_HEIGHT = 240f
        private const val PANEL_INSET = 4f
        private const val MAIN_PANEL_BOTTOM = 53f
        private const val MAP_INSET = 14f
        private const val MAP_BOTTOM = 62f
        private const val GRID_BOTTOM = 61f
        private const val BOXES_PANEL_TOP = 48f
        private const val BOX_INSET = 14f
        private const val BOX_TOP = 38f
        private const val BOX_BOTTOM = 14f

        private const val BOXES = 3
        private const val BOX_GAP = 6f
        private const val FONT_PIXEL = 0.8f
    }
}
