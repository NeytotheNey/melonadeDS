package me.magnum.melonds.ui.emulator.companion

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import me.magnum.melonds.ui.common.pixel.PIXEL_FONT
import me.magnum.melonds.ui.common.pixel.UNITS_PER_EM
import me.magnum.melonds.ui.common.pixel.UNITS_PER_FONT_PIXEL
import kotlin.math.roundToInt

/** Draws a companion's rectangles and text. */
internal class CompanionPainter(context: Context, val theme: CompanionTheme) {
    val shapePaint = Paint()
    private val textPaint = Paint().apply { typeface = context.resources.getFont(PIXEL_FONT) }
    private val textBounds = Rect()

    fun fill(canvas: Canvas, area: CompanionArea, color: Int) {
        shapePaint.color = color
        canvas.drawRect(area.left.toFloat(), area.top.toFloat(), area.right.toFloat(), area.bottom.toFloat(), shapePaint)
    }

    /** [area] in [color] with an edge of [edgeSize] inside of it. */
    fun fill(canvas: Canvas, area: CompanionArea, color: Int, edgeSize: Int, edgeColor: Int) {
        fill(canvas, area, edgeColor)
        fill(canvas, area.inset(edgeSize), color)
    }

    /** One line with its capitals around [centerY], from [x] on or, with [isAtEnd], up to it. */
    fun drawText(canvas: Canvas, text: String, x: Float, centerY: Float, color: Int, fontPixel: Int, isAtEnd: Boolean = false) {
        setFont(fontPixel)
        val left = if (isAtEnd) x - textPaint.measureText(text) else x
        textPaint.getTextBounds("0", 0, 1, textBounds)
        textPaint.color = color
        canvas.drawText(text, left.roundToInt().toFloat(), (centerY + textBounds.height() / 2f).roundToInt().toFloat(), textPaint)
    }

    fun measureText(text: String, fontPixel: Int): Float {
        setFont(fontPixel)
        return textPaint.measureText(text)
    }

    private fun setFont(fontPixel: Int) {
        textPaint.textSize = fontPixel * UNITS_PER_EM / UNITS_PER_FONT_PIXEL
    }
}
