package me.magnum.melonds.ui.emulator.companion

import kotlin.math.roundToInt

/** Where a PlainPainter has the companion's parts: all of it grows with the view. */
internal object PlainLayout {
    // In units, distances from the view's edges; those to a bottom or for the lower panel from the lower one
    private const val PANEL_INSET = 4f
    private const val MAIN_PANEL_BOTTOM = 53f
    private const val MAP_INSET = 14f
    private const val MAP_BOTTOM = 62f
    private const val GRID_INSET = 12f
    private const val GRID_BOTTOM = 61f
    private const val BOXES_PANEL_TOP = 48f
    private const val BOX_INSET = 14f
    private const val BOX_TOP = 38f
    private const val BOX_BOTTOM = 14f

    private const val BOXES = 3
    private const val BOX_GAP = 6f

    /** Of a view of this size. */
    fun create(width: Int, height: Int): CompanionLayout {
        val unit = CompanionLayout.getUnit(width, height)
        val unitsWide = width / unit
        val unitsHigh = height / unit
        fun px(units: Float) = (units * unit).roundToInt()
        fun area(left: Float, top: Float, right: Float, bottom: Float) = CompanionArea(px(left), px(top), px(right), px(bottom))
        fun mainArea(inset: Float, bottom: Float) = area(inset, inset, unitsWide - inset, unitsHigh - bottom)

        val boxWidth = (unitsWide - 2 * BOX_INSET - (BOXES - 1) * BOX_GAP) / BOXES
        return CompanionLayout(
            unit,
            mainPanel = mainArea(PANEL_INSET, MAIN_PANEL_BOTTOM),
            boxesPanel = area(PANEL_INSET, unitsHigh - BOXES_PANEL_TOP, unitsWide - PANEL_INSET, unitsHigh - PANEL_INSET),
            map = mainArea(MAP_INSET, MAP_BOTTOM),
            grid = mainArea(GRID_INSET, GRID_BOTTOM),
            gridInset = GRID_INSET,
            boxes = List(BOXES) { index ->
                val left = BOX_INSET + index * (boxWidth + BOX_GAP)
                area(left, unitsHigh - BOX_TOP, left + boxWidth, unitsHigh - BOX_BOTTOM)
            },
        )
    }
}
