package me.magnum.melonds.ui.emulator.companion

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ColorMatrix
import android.graphics.ColorMatrixColorFilter
import android.graphics.Paint
import android.graphics.Rect
import androidx.annotation.StringRes

/** A cell with its [icon] and [label], and what its card adds while it is picked; [value] can be empty. */
internal class GridCell(val icon: Bitmap, val label: String, val name: String, val picture: Bitmap, val value: String, val description: String)

/** Cells at the right, of which one is always picked, and that one's card at the left. */
internal abstract class GridScreen<State : Any>(private val format: GridFormat, @StringRes nextLabel: Int) : CompanionScreen<State>() {
    // Over the card, which has nothing to tap
    override val isCloseButtonAtStart = true
    override val action = CompanionAction(nextLabel) { pick((pickedIndex + 1) % format.size) }

    protected var pickedIndex = 0
        private set

    private lateinit var grid: GridLayout
    private val bitmapPaint = Paint().apply { isFilterBitmap = false }
    private val usedPaint = Paint().apply {
        isFilterBitmap = false
        val gray = ColorMatrix().apply { setSaturation(0f) }
        gray.postConcat(ColorMatrix().apply { setScale(USED_BRIGHTNESS, USED_BRIGHTNESS, USED_BRIGHTNESS, 1f) })
        colorFilter = ColorMatrixColorFilter(gray)
    }
    private val target = Rect()

    /** Null for an empty cell. */
    protected abstract fun getCell(state: State, index: Int): GridCell?

    protected abstract fun isUsed(state: State, index: Int): Boolean

    override fun resize(newLayout: CompanionLayout) {
        super.resize(newLayout)
        grid = GridLayout(newLayout, format)
    }

    override fun tap(x: Float, y: Float): Boolean {
        val index = grid.findCell(x, y) ?: return false
        pick(index)
        return true
    }

    private fun pick(index: Int) {
        if (index != pickedIndex) {
            pickedIndex = index
            onChanged()
        }
    }

    override fun draw(canvas: Canvas, painter: CompanionPainter, state: State?) {
        painter.drawCardBack(canvas, grid.card)
        painter.drawCardBack(canvas, grid.description)
        // Before the cells, which cover text that is too long for the card in a small view
        state?.let { getCell(it, pickedIndex) }?.let { drawCard(canvas, painter, it, isUsed(state, pickedIndex)) }

        painter.drawCellsBack(canvas, grid.cells)
        for (index in 0 until format.size) {
            val isUsed = state != null && isUsed(state, index)
            drawCell(canvas, painter, grid.getCell(index), state?.let { getCell(it, index) }, isUsed, isPicked = index == pickedIndex)
        }
    }

    private fun drawCard(canvas: Canvas, painter: CompanionPainter, cell: GridCell, isUsed: Boolean) {
        val theme = painter.theme
        val picture = grid.picture
        val fontPixel = grid.cardFontPixel
        val line = layout.px(GridLayout.CARD_LINE)
        val nameY = picture.top - line / 2f
        painter.drawText(canvas, cell.name, picture.left.toFloat(), nameY, theme.dark, fontPixel)
        drawBitmap(canvas, cell.picture, picture, bitmapPaint)
        if (isUsed) {
            val usedY = if (grid.isUsedBesideName) nameY else drawUsedBack(canvas, painter)
            painter.drawText(canvas, USED, picture.right.toFloat(), usedY, theme.used, fontPixel, isAtEnd = true)
        }

        val values = CompanionArea(picture.left, picture.bottom, picture.right, picture.bottom + line)
        val padding = layout.px(VALUES_PADDING)
        painter.fill(canvas, values, theme.dark)
        painter.drawText(canvas, cell.label, (values.left + padding).toFloat(), values.centerY, theme.cardLabel, fontPixel)
        painter.drawText(canvas, cell.value, (values.right - padding).toFloat(), values.centerY, Color.WHITE, fontPixel, isAtEnd = true)

        val lineHeight = DESCRIPTION_LINE * layout.unit
        val firstLineY = grid.description.top + DESCRIPTION_TOP * layout.unit + lineHeight / 2
        cell.description.lineSequence().forEachIndexed { index, text ->
            painter.drawText(canvas, text, (grid.description.left + layout.px(DESCRIPTION_LEFT)).toFloat(), firstLineY + index * lineHeight, theme.dark, fontPixel)
        }
    }

    /** A corner of the picture for the text, where a small view has no room for it beside the name; the text's middle. */
    private fun drawUsedBack(canvas: Canvas, painter: CompanionPainter): Float {
        val picture = grid.picture
        val padding = layout.px(USED_PADDING)
        val width = painter.measureText(USED, grid.cardFontPixel).toInt()
        val back = CompanionArea(picture.right - width - padding, picture.bottom - layout.px(GridLayout.CARD_LINE), picture.right, picture.bottom)
        painter.fill(canvas, back, painter.theme.card)
        return back.centerY
    }

    private fun drawCell(canvas: Canvas, painter: CompanionPainter, area: CompanionArea, cell: GridCell?, isUsed: Boolean, isPicked: Boolean) {
        val theme = painter.theme
        if (isPicked) {
            painter.fill(canvas, area, theme.card, layout.px(GridLayout.CELL_EDGE), theme.highlight)
        } else {
            painter.fill(canvas, area, if (isUsed) theme.usedCell else theme.panel)
        }
        if (cell == null) {
            return
        }

        val iconSize = format.iconSize * grid.iconScale
        val gap = layout.px(GridLayout.ICON_GAP)
        val left = (area.centerX - (iconSize + gap + painter.measureText(cell.label, layout.fontPixel)) / 2).toInt()
        val top = (area.centerY - iconSize / 2f).toInt()
        drawBitmap(canvas, cell.icon, CompanionArea(left, top, left + iconSize, top + iconSize), if (isUsed) usedPaint else bitmapPaint)
        val labelColor = when {
            isPicked -> theme.dark
            isUsed -> theme.usedLabel
            else -> Color.WHITE
        }
        painter.drawText(canvas, cell.label, (left + iconSize + gap).toFloat(), area.centerY, labelColor, layout.fontPixel)
    }

    private fun drawBitmap(canvas: Canvas, bitmap: Bitmap, area: CompanionArea, paint: Paint) {
        target.set(area.left, area.top, area.right, area.bottom)
        canvas.drawBitmap(bitmap, null, target, paint)
    }

    private companion object {
        const val USED = "Used"
        const val USED_BRIGHTNESS = 0.45f

        // In units
        const val USED_PADDING = 2f
        const val VALUES_PADDING = 3f
        const val DESCRIPTION_LINE = 14f
        const val DESCRIPTION_TOP = 4f
        const val DESCRIPTION_LEFT = 5f
    }
}
