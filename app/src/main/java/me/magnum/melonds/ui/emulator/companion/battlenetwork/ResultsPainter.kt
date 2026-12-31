package me.magnum.melonds.ui.emulator.companion.battlenetwork

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import androidx.core.graphics.createBitmap
import androidx.core.graphics.withClip
import me.magnum.melonds.ui.emulator.companion.CompanionArea
import me.magnum.melonds.ui.emulator.companion.CompanionBox
import me.magnum.melonds.ui.emulator.companion.CompanionLayout
import me.magnum.melonds.ui.emulator.companion.CompanionPainter
import me.magnum.melonds.ui.emulator.companion.CompanionTheme

/** The look of the second game's results menu, with whole view pixels for each of the game's; [emblem] is the ROM's, or null if it has none. */
internal class ResultsPainter(context: Context, theme: CompanionTheme, private val emblem: Bitmap?) : CompanionPainter(context, theme) {
    // View pixels for each pixel of the game's menu, here called a unit
    private var unit = 1

    // Both panels, a pixel for each unit
    private lateinit var panels: Bitmap
    private val panelsPaint = Paint().apply { isFilterBitmap = false }
    private val mainSource = Rect()
    private val mainTarget = Rect()
    private val boxesSource = Rect()
    private val boxesTarget = Rect()

    override fun createLayout(width: Int, height: Int): CompanionLayout {
        val layout = ResultsLayout(width, height)
        unit = layout.unit
        drawPanels(layout)
        return layout.toCompanionLayout()
    }

    private fun drawPanels(layout: ResultsLayout) {
        panels = createBitmap(layout.unitsWide, layout.unitsHigh)
        val canvas = Canvas(panels)
        val frame = ResultsFrame(canvas, theme)
        val boxesPanel = layout.boxesPanel
        frame.drawPanel(layout.mainPanel, MAIN_BAR_HEIGHT)
        frame.drawPanel(boxesPanel, BOXES_BAR_HEIGHT)
        for (left in intArrayOf(boxesPanel.left + STUD_INSET, boxesPanel.right - STUD_INSET - STUD_SIZE)) {
            frame.drawStud(left, boxesPanel.top + STUD_TOP)
            frame.drawStud(left, boxesPanel.bottom - STUD_BOTTOM)
        }
        val emblemTop = layout.emblemTop
        emblem?.let { canvas.drawBitmap(it, ((layout.unitsWide - EMBLEM_WIDTH) / 2).toFloat(), emblemTop.toFloat(), null) }

        // The emblem is over the main panel's edge too, so the lower part starts at its top
        setPart(mainSource, mainTarget, 0, emblemTop)
        setPart(boxesSource, boxesTarget, emblemTop, layout.unitsHigh)
    }

    private fun setPart(source: Rect, target: Rect, top: Int, bottom: Int) {
        source.set(0, top, panels.width, bottom)
        target.set(0, top * unit, panels.width * unit, bottom * unit)
    }

    override fun drawMainPanel(canvas: Canvas) = canvas.drawBitmap(panels, mainSource, mainTarget, panelsPaint)

    override fun drawBoxesPanel(canvas: Canvas) = canvas.drawBitmap(panels, boxesSource, boxesTarget, panelsPaint)

    override fun drawBox(canvas: Canvas, area: CompanionArea, box: CompanionBox, isOpen: Boolean) {
        if (isOpen) {
            // Higher, so that its mark is around the text's outline
            val steps = getSteps(area.copy(top = area.top - OPEN_GROWTH * unit, bottom = area.bottom + OPEN_GROWTH * unit))
            steps.forEach { fill(canvas, it.inset(-unit), theme.highlight) }
            steps.forEach { fill(canvas, it, theme.dark) }
        } else {
            val steps = getSteps(area)
            steps.forEach { fill(canvas, it.copy(right = it.right + unit), ResultsFrame.LIGHT) }
            steps.forEach { fill(canvas, it, theme.dark) }
            fill(canvas, CompanionArea(area.left, area.bottom, steps.last().right + unit, area.bottom + unit), ResultsFrame.LIGHT)
        }

        val labelX = (area.left + LABEL_INSET * unit).toFloat()
        val valueX = (area.right - VALUE_INSET * unit).toFloat()
        drawOutline(canvas, area, box.label, labelX, isAtEnd = false, isOpen)
        drawOutline(canvas, area, box.shownValue, valueX, isAtEnd = true, isOpen)
        drawText(canvas, box.label, labelX, area.centerY, theme.boxLabel, unit)
        val isPlain = box.valueColor == Color.WHITE
        drawText(canvas, box.shownValue, valueX, area.centerY, if (isPlain) theme.boxLabel else box.valueColor, unit, isAtEnd = true)
        val middle = area.centerY.toInt()
        canvas.withClip(area.left, middle - unit, area.right, middle + unit) {
            drawText(this, box.shownValue, valueX, area.centerY, if (isPlain) Color.WHITE else GREEN_SHINE, unit, isAtEnd = true)
        }
    }

    /** The bar's slanted ends as stairs, from the top one down. */
    private fun getSteps(area: CompanionArea) = List(BAR_STEPS) { step ->
        val height = area.height / unit
        fun getTop(step: Int) = area.top + (step * height + BAR_STEPS - 1) / BAR_STEPS * unit
        val shift = (BAR_STEPS - 1 - step) * unit
        CompanionArea(area.left + shift, getTop(step), area.right - (BAR_STEPS - 1) * unit + shift, getTop(step + 1))
    }

    /** One unit at the text's sides and two above and below it, with a light edge where it is lower than a closed box. */
    private fun drawOutline(canvas: Canvas, area: CompanionArea, text: String, x: Float, isAtEnd: Boolean, isOpen: Boolean) {
        if (!isOpen) {
            canvas.withClip(area.left, area.bottom, area.right, layout.boxesPanel.bottom) {
                drawText(this, text, x, area.centerY + 2 * unit, ResultsFrame.LIGHT, unit, isAtEnd, spread = unit)
            }
        }
        drawText(canvas, text, x, area.centerY - unit, theme.dark, unit, isAtEnd, spread = unit)
        drawText(canvas, text, x, area.centerY + unit, theme.dark, unit, isAtEnd, spread = unit)
    }

    override fun drawMapBack(canvas: Canvas) {
        val map = layout.map
        val edge = CompanionArea(map.left - 2 * unit, map.top - 2 * unit, map.right + unit, map.bottom + unit)
        drawEdge(canvas, edge.shift(unit), ResultsFrame.LIGHT)
        drawEdge(canvas, edge, theme.dark)
        fill(canvas, map, theme.dark)
    }

    private fun drawEdge(canvas: Canvas, area: CompanionArea, color: Int) {
        fill(canvas, area.copy(bottom = area.top + unit), color)
        fill(canvas, area.copy(top = area.bottom - unit), color)
        fill(canvas, area.copy(right = area.left + unit), color)
        fill(canvas, area.copy(left = area.right - unit), color)
    }

    override fun drawCardBack(canvas: Canvas, area: CompanionArea) {
        fill(canvas, area.shift(unit), ResultsFrame.LIGHT)
        fill(canvas, area, theme.card, unit, theme.dark)
    }

    override fun drawCellsBack(canvas: Canvas, area: CompanionArea) {
        fill(canvas, area.shift(unit), ResultsFrame.LIGHT)
        fill(canvas, area, theme.dark)
    }

    companion object {
        // As BattleNetworkEmblem.h has them
        const val EMBLEM_WIDTH = 32
        const val EMBLEM_HEIGHT = 25

        private val GREEN_SHINE = Color.rgb(239, 255, 222)

        // All below in units
        private const val MAIN_BAR_HEIGHT = 5
        private const val BOXES_BAR_HEIGHT = 7

        // Of the lower panel
        private const val STUD_SIZE = 3
        private const val STUD_INSET = 8
        private const val STUD_TOP = 14
        private const val STUD_BOTTOM = 7

        private const val BAR_STEPS = 6
        private const val OPEN_GROWTH = 4
        private const val LABEL_INSET = 7
        private const val VALUE_INSET = 6
    }
}
