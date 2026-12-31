package me.magnum.melonds.ui.emulator.companion

import kotlin.math.roundToInt

/** Where a PlainPainter has the companion's parts: all of it grows with the view. */
internal class PlainLayout(width: Int, height: Int) {
    private val unit = CompanionLayout.getUnit(width, height)
    private val unitsWide = width / unit
    private val unitsHigh = height / unit

    /** The frame around the open screen. */
    val mainPanel = mainArea(PANEL_INSET, MAIN_PANEL_BOTTOM)

    fun toCompanionLayout(): CompanionLayout {
        val boxWidth = (unitsWide - 2 * BOX_INSET - (BOXES - 1) * BOX_GAP) / BOXES
        return CompanionLayout(
            unit,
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

    private fun mainArea(inset: Float, bottom: Float) = area(inset, inset, unitsWide - inset, unitsHigh - bottom)

    private fun area(left: Float, top: Float, right: Float, bottom: Float) = CompanionArea(px(left), px(top), px(right), px(bottom))

    private fun px(units: Float) = (units * unit).roundToInt()

    private companion object {
        // In units, distances from the view's edges; those to a bottom or for the lower panel from the lower one
        const val PANEL_INSET = 4f
        const val MAIN_PANEL_BOTTOM = 53f
        const val MAP_INSET = 14f
        const val MAP_BOTTOM = 62f
        const val GRID_INSET = 12f
        const val GRID_BOTTOM = 61f
        const val BOXES_PANEL_TOP = 48f
        const val BOX_INSET = 14f
        const val BOX_TOP = 38f
        const val BOX_BOTTOM = 14f

        const val BOXES = 3
        const val BOX_GAP = 6f
    }
}
