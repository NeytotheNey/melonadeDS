package me.magnum.melonds.ui.settings.rows

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.util.AttributeSet
import android.view.View
import androidx.annotation.ColorInt
import me.magnum.melonds.ui.common.pixel.iconAndroidBitmap
import me.magnum.melonds.ui.common.pixel.pixelCellPx
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelIcons

// Cells must stay sharp when scaled up
private val CELL_PAINT = Paint().apply {
    isFilterBitmap = false
    isAntiAlias = false
}

/** The cell size of the pixel UI on this view's display. */
internal val View.cellPx: Int get() = pixelCellPx(resources.displayMetrics.density)

/** Draws a one-pixel-per-cell [bitmap] scaled up to [cell] device pixels per cell, with its top-left at ([left], [top]). */
internal fun Canvas.drawCells(bitmap: Bitmap, left: Int, top: Int, cell: Int) {
    drawBitmap(bitmap, null, Rect(left, top, left + bitmap.width * cell, top + bitmap.height * cell), CELL_PAINT)
}

/** [offset] rounded down to whole cells, so centered drawings stay on the cell grid. */
internal fun floorToCell(offset: Int, cell: Int) = Math.floorDiv(offset, cell) * cell

/** A pixel icon with its one-cell drop shadow, in the ink the row it sits in gives it. */
class PixelIconView(context: Context, attrs: AttributeSet?) : View(context, attrs) {

    var icon: PixelIcon = PixelIcons.ARROW_RIGHT
        set(value) {
            if (field === value) return
            field = value
            bitmap = null
            requestLayout()
            invalidate()
        }

    @ColorInt private var ink = 0
    @ColorInt private var shadow = 0
    private var bitmap: Bitmap? = null

    init {
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
    }

    fun setInk(@ColorInt ink: Int, @ColorInt shadow: Int) {
        if (this.ink == ink && this.shadow == shadow) return
        this.ink = ink
        this.shadow = shadow
        bitmap = null
        invalidate()
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        // The shadow adds one cell to each side
        val cell = cellPx
        setMeasuredDimension(
            resolveSize((icon.width + 1) * cell + paddingLeft + paddingRight, widthMeasureSpec),
            resolveSize((icon.height + 1) * cell + paddingTop + paddingBottom, heightMeasureSpec),
        )
    }

    override fun onRtlPropertiesChanged(layoutDirection: Int) {
        super.onRtlPropertiesChanged(layoutDirection)
        bitmap = null
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        val cell = cellPx
        // The arrow points to the end side, as the chevron it replaced was mirrored in right-to-left layouts
        val drawnIcon = if (icon === PixelIcons.ARROW_RIGHT && layoutDirection == LAYOUT_DIRECTION_RTL) PixelIcons.ARROW_LEFT else icon
        val cells = bitmap ?: iconAndroidBitmap(drawnIcon, ink, shadow).also { bitmap = it }
        canvas.drawCells(cells, floorToCell((width - cells.width * cell) / 2, cell), floorToCell((height - cells.height * cell) / 2, cell), cell)
    }
}
