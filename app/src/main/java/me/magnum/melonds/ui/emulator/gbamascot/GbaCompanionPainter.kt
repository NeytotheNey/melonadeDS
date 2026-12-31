package me.magnum.melonds.ui.emulator.gbamascot

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import me.magnum.melonds.ui.common.pixel.PIXEL_FONT
import me.magnum.melonds.ui.common.pixel.UNITS_PER_EM
import me.magnum.melonds.ui.common.pixel.UNITS_PER_FONT_PIXEL
import kotlin.math.roundToInt

/** Draws the companion's rectangles and text in the game's colors. */
internal class GbaCompanionPainter(context: Context) {
    val shapePaint = Paint()
    private val textPaint = Paint().apply { typeface = context.resources.getFont(PIXEL_FONT) }
    private val textBounds = Rect()

    fun fill(canvas: Canvas, area: GbaCompanionArea, color: Int) {
        shapePaint.color = color
        canvas.drawRect(area.left.toFloat(), area.top.toFloat(), area.right.toFloat(), area.bottom.toFloat(), shapePaint)
    }

    /** [area] in [color] with an edge of [edgeSize] inside of it. */
    fun fill(canvas: Canvas, area: GbaCompanionArea, color: Int, edgeSize: Int, edgeColor: Int) {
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

    companion object {
        val BACKDROP = Color.rgb(255, 222, 239)
        val FRAME = Color.rgb(247, 140, 0)
        val FRAME_EDGE = Color.rgb(206, 90, 49)
        val SLATE = Color.rgb(90, 107, 107)
        val DARK = Color.rgb(49, 57, 57)
        val CREAM = Color.rgb(255, 247, 206)
        val LABEL = Color.rgb(231, 231, 173)
        val GREEN = Color.rgb(132, 255, 82)
        val YELLOW = Color.rgb(255, 231, 49)
        val MARKER = Color.rgb(239, 49, 74)
        val USED = Color.rgb(179, 38, 30)
        val USED_CELL = Color.rgb(61, 71, 71)
        val USED_LETTER = Color.rgb(156, 165, 165)
    }
}
