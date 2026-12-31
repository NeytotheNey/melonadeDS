package me.magnum.melonds.ui.emulator.companion.battlenetwork

import me.magnum.melonds.ui.emulator.companion.CompanionArea
import me.magnum.melonds.ui.emulator.companion.CompanionLayout
import kotlin.math.min

/** Where a ResultsPainter has the companion's parts; its panels and boxes are in units, of [unit] whole view pixels each. */
internal class ResultsLayout(private val width: Int, private val height: Int) {
    val unit = min(width / MIN_WIDTH, height / MIN_HEIGHT).coerceAtLeast(1)
    val unitsWide = (width / unit).coerceAtLeast(MIN_WIDTH)
    val unitsHigh = (height / unit).coerceAtLeast(MIN_HEIGHT)

    private val margin = if (unitsWide < FULL_WIDTH) 1 else 2
    val boxesPanel = CompanionArea(margin, unitsHigh - margin - BOXES_PANEL_HEIGHT, unitsWide - margin, unitsHigh - margin)
    val mainPanel = CompanionArea(margin, margin, unitsWide - margin, boxesPanel.top - PANEL_GAP)

    /** Right under the open screen's part of the main panel, whose edge the emblem covers. */
    val emblemTop = mainPanel.bottom - EMBLEM_OVER_PANEL

    /** As wide as in the design, with what the view has more or less than it shared among them. */
    val boxes = run {
        val extraWidth = boxesPanel.width - 2 * BOX_INSET - (BOX_WIDTHS.size - 1) * BOX_GAP - BOX_WIDTHS.sum()
        val top = boxesPanel.top + BOX_TOP
        List(BOX_WIDTHS.size) { index ->
            fun getLeft(index: Int) = boxesPanel.left + BOX_INSET + BOX_WIDTHS.take(index).sum() + index * BOX_GAP + extraWidth * index / BOX_WIDTHS.size
            CompanionArea(getLeft(index), top, getLeft(index + 1) - BOX_GAP, top + BOX_HEIGHT)
        }
    }

    /** In view pixels; what is on the screens grows with the view and not in whole units, so that it is as large as in other looks. */
    fun toCompanionLayout(): CompanionLayout {
        val contentUnit = CompanionLayout.getUnit(width, height)
        val contentBottom = emblemTop - 2
        return CompanionLayout(
            contentUnit,
            toPixels(mainPanel),
            toPixels(boxesPanel),
            map = toPixels(CompanionArea(mainPanel.left + MAP_INSET, mainPanel.top + MAP_INSET, mainPanel.right - MAP_INSET, contentBottom)),
            grid = toPixels(CompanionArea(mainPanel.left + GRID_INSET, mainPanel.top + GRID_INSET, mainPanel.right - GRID_INSET - 1, contentBottom)),
            gridInset = (margin + GRID_INSET) * unit / contentUnit,
            boxes.map(::toPixels),
        )
    }

    private fun toPixels(area: CompanionArea) = CompanionArea(area.left * unit, area.top * unit, area.right * unit, area.bottom * unit)

    private companion object {
        // From the first width on the longest values fit their boxes, from the second on there is room for the whole margin
        const val MIN_WIDTH = 310
        const val FULL_WIDTH = 320
        const val MIN_HEIGHT = 240

        const val BOXES_PANEL_HEIGHT = 50
        const val PANEL_GAP = 4
        const val EMBLEM_OVER_PANEL = 4

        // From the main panel's edges; both have an edge around them
        const val MAP_INSET = 12
        const val GRID_INSET = 10

        // Of the lower panel
        const val BOX_INSET = 9
        const val BOX_TOP = 26
        const val BOX_HEIGHT = 10
        const val BOX_GAP = 3
        val BOX_WIDTHS = listOf(90, 106, 96)
    }
}
