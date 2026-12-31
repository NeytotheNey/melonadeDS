package me.magnum.melonds.ui.emulator.companion

import android.content.Context
import android.graphics.Canvas

/** Flat panels and boxes that grow with the view. */
internal class PlainPainter(context: Context, theme: CompanionTheme) : CompanionPainter(context, theme) {
    private lateinit var mainPanel: CompanionArea

    override fun createLayout(width: Int, height: Int): CompanionLayout {
        val layout = PlainLayout(width, height)
        mainPanel = layout.mainPanel
        return layout.toCompanionLayout()
    }

    override fun drawMainPanel(canvas: Canvas) = drawPanel(canvas, mainPanel)

    override fun drawBoxesPanel(canvas: Canvas) = drawPanel(canvas, layout.boxesPanel)

    private fun drawPanel(canvas: Canvas, area: CompanionArea) {
        val edge = layout.px(1f)
        fill(canvas, area, theme.frame, edge, theme.frameEdge)
        fill(canvas, area.inset(layout.px(4f)), theme.panel, edge, theme.frameEdge)
    }

    override fun drawBox(canvas: Canvas, area: CompanionArea, box: CompanionBox, isOpen: Boolean) {
        val padding = layout.px(BOX_PADDING)
        if (isOpen) {
            fill(canvas, area.inset(-layout.px(1f)), theme.highlight)
        }
        fill(canvas, area, theme.dark)
        drawText(canvas, box.label, (area.left + padding).toFloat(), area.centerY, theme.boxLabel, layout.fontPixel)
        drawText(canvas, box.shownValue, (area.right - padding).toFloat(), area.centerY, box.valueColor, layout.fontPixel, isAtEnd = true)
    }

    override fun drawMapBack(canvas: Canvas) = fill(canvas, layout.map.inset(-layout.px(MAP_EDGE)), theme.dark)

    override fun drawCardBack(canvas: Canvas, area: CompanionArea) = fill(canvas, area, theme.card, layout.px(1f), theme.dark)

    override fun drawCellsBack(canvas: Canvas, area: CompanionArea) = fill(canvas, area, theme.dark)

    private companion object {
        // In units
        const val BOX_PADDING = 6f
        const val MAP_EDGE = 2f
    }
}
