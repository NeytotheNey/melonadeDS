package me.magnum.melonds.ui.settings.rows

import android.graphics.Canvas
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.drawable.Drawable
import android.view.View
import androidx.annotation.ColorInt

/** The one pixel frame of a panel, with its top end and bottom start corners cut by [cut] pixels. */
internal class TerminalPanelDrawable(@ColorInt color: Int, private val cut: Float, private val line: Float) : Drawable() {

    private val path = Path()
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        this.color = color
        style = Paint.Style.STROKE
        strokeWidth = line
    }

    override fun draw(canvas: Canvas) {
        path.setCutBox(bounds.width().toFloat(), bounds.height().toFloat(), cut, line / 2, layoutDirection == View.LAYOUT_DIRECTION_RTL)
        canvas.drawPath(path, paint)
    }

    override fun onLayoutDirectionChanged(layoutDirection: Int) = true

    override fun setAlpha(alpha: Int) {
        paint.alpha = alpha
    }

    override fun setColorFilter(colorFilter: ColorFilter?) {
        paint.colorFilter = colorFilter
    }

    @Deprecated("Deprecated in Java")
    override fun getOpacity() = PixelFormat.TRANSLUCENT
}
