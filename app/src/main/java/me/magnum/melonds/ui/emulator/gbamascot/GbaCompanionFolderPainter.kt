package me.magnum.melonds.ui.emulator.gbamascot

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ColorMatrix
import android.graphics.ColorMatrixColorFilter
import android.graphics.Paint
import android.graphics.Rect

/** Draws the companion's folder screen: the picked chip's card at the left, all chips at the right. */
internal class GbaCompanionFolderPainter(private val painter: GbaCompanionPainter) {
    private val bitmapPaint = Paint().apply { isFilterBitmap = false }
    private val usedPaint = Paint().apply {
        isFilterBitmap = false
        val gray = ColorMatrix().apply { setSaturation(0f) }
        gray.postConcat(ColorMatrix().apply { setScale(USED_BRIGHTNESS, USED_BRIGHTNESS, USED_BRIGHTNESS, 1f) })
        colorFilter = ColorMatrixColorFilter(gray)
    }
    private val target = Rect()

    fun draw(canvas: Canvas, layout: GbaCompanionLayout, folder: GbaCompanionFolder?, pickedSlot: Int) {
        val edge = layout.px(EDGE)
        painter.fill(canvas, layout.card, GbaCompanionPainter.CREAM, edge, GbaCompanionPainter.DARK)
        painter.fill(canvas, layout.description, GbaCompanionPainter.CREAM, edge, GbaCompanionPainter.DARK)
        folder?.slots?.getOrNull(pickedSlot)?.let { drawCard(canvas, layout, it, folder.isUsed(pickedSlot)) }

        painter.fill(canvas, layout.chips, GbaCompanionPainter.DARK)
        for (slot in 0 until GbaCompanionFolder.SIZE) {
            drawCell(canvas, layout, layout.getCell(slot), folder?.slots?.getOrNull(slot), isUsed = folder?.isUsed(slot) == true, isPicked = slot == pickedSlot)
        }
    }

    private fun drawCard(canvas: Canvas, layout: GbaCompanionLayout, slot: GbaCompanionSlot, isUsed: Boolean) {
        val picture = layout.picture
        val fontPixel = layout.cardFontPixel
        val line = layout.px(GbaCompanionLayout.CARD_LINE)
        val nameY = picture.top - line / 2f
        painter.drawText(canvas, slot.chip.name, picture.left.toFloat(), nameY, GbaCompanionPainter.DARK, fontPixel)
        if (isUsed) {
            painter.drawText(canvas, "Used", picture.right.toFloat(), nameY, GbaCompanionPainter.USED, fontPixel, isAtEnd = true)
        }
        drawBitmap(canvas, slot.chip.picture, picture, bitmapPaint)

        val values = GbaCompanionArea(picture.left, picture.bottom, picture.right, picture.bottom + line)
        val padding = layout.px(VALUES_PADDING)
        painter.fill(canvas, values, GbaCompanionPainter.DARK)
        painter.drawText(canvas, slot.code, (values.left + padding).toFloat(), values.centerY, GbaCompanionPainter.YELLOW, fontPixel)
        painter.drawText(canvas, slot.chip.damage, (values.right - padding).toFloat(), values.centerY, Color.WHITE, fontPixel, isAtEnd = true)

        val lineHeight = DESCRIPTION_LINE * layout.unit
        val firstLineY = layout.description.top + DESCRIPTION_TOP * layout.unit + lineHeight / 2
        slot.chip.description.lineSequence().forEachIndexed { index, text ->
            painter.drawText(canvas, text, (layout.description.left + layout.px(DESCRIPTION_LEFT)).toFloat(), firstLineY + index * lineHeight, GbaCompanionPainter.DARK, fontPixel)
        }
    }

    private fun drawCell(canvas: Canvas, layout: GbaCompanionLayout, cell: GbaCompanionArea, slot: GbaCompanionSlot?, isUsed: Boolean, isPicked: Boolean) {
        val color = if (isUsed) GbaCompanionPainter.USED_CELL else GbaCompanionPainter.SLATE
        if (isPicked) {
            painter.fill(canvas, cell, GbaCompanionPainter.CREAM, layout.px(GbaCompanionLayout.CELL_EDGE), GbaCompanionPainter.GREEN)
        } else {
            painter.fill(canvas, cell, color)
        }
        if (slot == null) {
            return
        }

        val iconSize = GbaCompanionLayout.ICON_SIZE * layout.iconScale
        val gap = layout.px(GbaCompanionLayout.ICON_GAP)
        val left = (cell.centerX - (iconSize + gap + painter.measureText(slot.code, layout.fontPixel)) / 2).toInt()
        val top = (cell.centerY - iconSize / 2f).toInt()
        drawBitmap(canvas, slot.chip.icon, GbaCompanionArea(left, top, left + iconSize, top + iconSize), if (isUsed) usedPaint else bitmapPaint)
        val letterColor = when {
            isPicked -> GbaCompanionPainter.DARK
            isUsed -> GbaCompanionPainter.USED_LETTER
            else -> Color.WHITE
        }
        painter.drawText(canvas, slot.code, (left + iconSize + gap).toFloat(), cell.centerY, letterColor, layout.fontPixel)
    }

    private fun drawBitmap(canvas: Canvas, bitmap: Bitmap, area: GbaCompanionArea, paint: Paint) {
        target.set(area.left, area.top, area.right, area.bottom)
        canvas.drawBitmap(bitmap, null, target, paint)
    }

    private companion object {
        const val USED_BRIGHTNESS = 0.45f

        // In units
        const val EDGE = 1f
        const val VALUES_PADDING = 3f
        const val DESCRIPTION_LINE = 14f
        const val DESCRIPTION_TOP = 4f
        const val DESCRIPTION_LEFT = 5f
    }
}
