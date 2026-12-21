package me.magnum.melonds.ui.settings.rows

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.util.AttributeSet
import android.view.View
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.Checkable
import me.magnum.melonds.ui.common.pixel.PixelPalette
import me.magnum.melonds.ui.common.pixel.SWITCH_COLUMNS
import me.magnum.melonds.ui.common.pixel.SWITCH_ROWS
import me.magnum.melonds.ui.common.pixel.switchBitmap

/** The pixel on/off switch of switch and check box rows; Checkable, so the preference sets it, and the row takes the clicks. */
class PixelSwitchView(context: Context, attrs: AttributeSet?) : View(context, attrs), Checkable {

    var palette: PixelPalette? = null
        set(value) {
            if (field == value) return
            field = value
            bitmap = null
            invalidate()
        }

    private var checked = false
    private var bitmap: Bitmap? = null

    override fun setChecked(checked: Boolean) {
        if (this.checked == checked) return
        this.checked = checked
        bitmap = null
        invalidate()
    }

    override fun isChecked() = checked

    override fun toggle() {
        isChecked = !checked
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val cell = cellPx
        setMeasuredDimension(resolveSize(SWITCH_COLUMNS * cell, widthMeasureSpec), resolveSize(SWITCH_ROWS * cell, heightMeasureSpec))
    }

    override fun onDraw(canvas: Canvas) {
        val palette = palette ?: return
        val cell = cellPx
        val cells = bitmap ?: switchBitmap(checked, palette).also { bitmap = it }
        canvas.drawCells(cells, floorToCell((width - cells.width * cell) / 2, cell), floorToCell((height - cells.height * cell) / 2, cell), cell)
    }

    override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
        super.onInitializeAccessibilityNodeInfo(info)
        info.isCheckable = true
        info.isChecked = checked
    }
}
