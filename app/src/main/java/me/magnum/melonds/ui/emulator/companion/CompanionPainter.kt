package me.magnum.melonds.ui.emulator.companion

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import me.magnum.melonds.ui.common.pixel.PIXEL_FONT
import me.magnum.melonds.ui.common.pixel.UNITS_PER_EM
import me.magnum.melonds.ui.common.pixel.UNITS_PER_FONT_PIXEL
import kotlin.math.roundToInt

/** Draws a companion's rectangles and text, and as one subclass for each look the panels, the boxes and what is behind the screens' parts. */
internal abstract class CompanionPainter(context: Context, val theme: CompanionTheme) {
    /** Known from the first [resize] on. */
    lateinit var layout: CompanionLayout
        private set

    val shapePaint = Paint()
    private val textPaint = Paint().apply { typeface = context.resources.getFont(PIXEL_FONT) }
    private val textBounds = Rect()

    /** Before the first drawing and for each new size of the view. */
    fun resize(width: Int, height: Int) {
        layout = createLayout(width, height)
    }

    /** Also makes what drawing at this size needs. */
    protected abstract fun createLayout(width: Int, height: Int): CompanionLayout

    abstract fun drawMainPanel(canvas: Canvas)

    abstract fun drawBoxesPanel(canvas: Canvas)

    abstract fun drawBox(canvas: Canvas, area: CompanionArea, box: CompanionBox, isOpen: Boolean)

    /** The layout's map area without a map, and the edge around it. */
    abstract fun drawMapBack(canvas: Canvas)

    /** An empty card with its edge. */
    abstract fun drawCardBack(canvas: Canvas, area: CompanionArea)

    /** What shows between a grid's cells. */
    abstract fun drawCellsBack(canvas: Canvas, area: CompanionArea)

    fun fill(canvas: Canvas, area: CompanionArea, color: Int) {
        shapePaint.color = color
        canvas.drawRect(area.left.toFloat(), area.top.toFloat(), area.right.toFloat(), area.bottom.toFloat(), shapePaint)
    }

    /** [area] in [color] with an edge of [edgeSize] inside of it. */
    fun fill(canvas: Canvas, area: CompanionArea, color: Int, edgeSize: Int, edgeColor: Int) {
        fill(canvas, area, edgeColor)
        fill(canvas, area.inset(edgeSize), color)
    }

    /** One line with its capitals around [centerY], from [x] on or, with [isAtEnd], up to it; [spread] makes it that much larger on all sides, for an outline. */
    fun drawText(canvas: Canvas, text: String, x: Float, centerY: Float, color: Int, fontPixel: Int, isAtEnd: Boolean = false, spread: Int = 0) {
        setFont(text, fontPixel)
        textPaint.style = if (spread > 0) Paint.Style.FILL_AND_STROKE else Paint.Style.FILL
        textPaint.strokeWidth = 2f * spread
        val left = if (isAtEnd) x - textPaint.measureText(text) else x
        textPaint.getTextBounds(if (text == STAR) STAR else "0", 0, 1, textBounds)
        textPaint.color = color
        canvas.drawText(text, left.roundToInt().toFloat(), (centerY - textBounds.exactCenterY()).roundToInt().toFloat(), textPaint)
    }

    fun measureText(text: String, fontPixel: Int): Float {
        setFont(text, fontPixel)
        // Without the space after the star, for which a grid's cell has no room
        val space = if (text == STAR) getStarPixel(fontPixel) else 0
        return textPaint.measureText(text) - space
    }

    private fun setFont(text: String, fontPixel: Int) {
        val pixel = if (text == STAR) getStarPixel(fontPixel) else fontPixel
        textPaint.textSize = pixel * UNITS_PER_EM / UNITS_PER_FONT_PIXEL
    }

    // Nearly twice as large, as twice is too wide for a grid's cell
    private fun getStarPixel(fontPixel: Int) = 2 * fontPixel - 1

    private companion object {
        // As a chip's code it stands for a letter, but the font has it small and high
        const val STAR = "*"
    }
}
