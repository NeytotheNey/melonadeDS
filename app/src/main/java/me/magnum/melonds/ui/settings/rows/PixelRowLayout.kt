package me.magnum.melonds.ui.settings.rows

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.util.AttributeSet
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.TextView
import androidx.compose.ui.graphics.toArgb
import androidx.core.view.children
import androidx.core.view.isVisible
import me.magnum.melonds.ui.common.pixel.PixelPalette
import me.magnum.melonds.ui.common.pixel.dividerColor
import me.magnum.melonds.ui.common.pixel.focusBandAndroidBitmap

// Keeps a disabled title at 4:1 contrast or more on every preset palette, about half of an enabled one's (Console white: 4.1 to 10.7)
private const val DISABLED_ALPHA = 0.65f
// The smallest band whose cut corners keep every edge and the shadow row
private const val MIN_BAND_CELLS = 5

/**
 * A flat settings row: the accent band fills it while it is focused, pressed or [isActivated], and a one-cell line
 * from the start edge of its first text that shows marks its bottom otherwise. It gives its texts, icons, switch and slider the ink that
 * goes on the band or on the background.
 */
class PixelRowLayout(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    var palette: PixelPalette? = null
        set(value) {
            if (field == value) return
            field = value
            band = null
            applyInk()
            invalidate()
        }

    /** Whether the line shows at the bottom; not above a group label. */
    var showsDivider = true
        set(value) {
            if (field == value) return
            field = value
            invalidate()
        }

    private var banded = false
    private var band: Bitmap? = null
    private val linePaint = Paint()
    // The line starts at the first text that shows; some rows have no title
    private val firstText: View?
        get() = sequenceOf(android.R.id.title, android.R.id.summary).mapNotNull { findViewById<View>(it) }.firstOrNull { it.isVisible }

    init {
        setWillNotDraw(false)
    }

    /** Gives the texts the ink for the row's current state again, as the preference library resets the title's color on each bind. */
    fun refreshInk() {
        banded = isBanded
        applyInk()
        invalidate()
    }

    private val isBanded get() = isPressed || isFocused || isActivated

    override fun drawableStateChanged() {
        super.drawableStateChanged()
        if (isBanded != banded) refreshInk()
        val alpha = if (isEnabled) 1f else DISABLED_ALPHA
        children.forEach { it.alpha = alpha }
    }

    private fun applyInk() {
        val palette = palette ?: return
        val colors = if (banded) palette.accent else palette.tiles
        val detail = if (banded) palette.accent.ink else palette.muted.toArgb()
        applyInk(this, palette, colors.ink, colors.inkShadow, detail)
    }

    private fun applyInk(group: ViewGroup, palette: PixelPalette, ink: Int, inkShadow: Int, detail: Int) {
        group.children.forEach { child ->
            when (child) {
                is TextView -> child.setTextColor(if (child.id == android.R.id.title) ink else detail)
                is PixelIconView -> child.setInk(ink, inkShadow)
                is PixelSwitchView -> child.palette = palette
                is PixelSliderView -> {
                    child.palette = palette
                    child.banded = banded
                }
                is ViewGroup -> applyInk(child, palette, ink, inkShadow, detail)
            }
        }
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        band = null
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val palette = palette ?: return
        val cell = cellPx
        if (banded) {
            // On the whole cells of the row, centered
            val columns = width / cell
            val rows = height / cell
            if (columns < MIN_BAND_CELLS || rows < MIN_BAND_CELLS) return
            val cells = band ?: focusBandAndroidBitmap(columns, rows, palette.accent).also { band = it }
            canvas.drawCells(cells, (width - columns * cell) / 2, (height - rows * cell) / 2, cell)
        } else if (showsDivider) {
            drawDivider(canvas, palette, cell)
        }
    }

    // One cell tall at the bottom, from the first text's start edge to the row's end, mirrored in right-to-left layouts
    private fun drawDivider(canvas: Canvas, palette: PixelPalette, cell: Int) {
        val text = firstText ?: return
        val bounds = Rect()
        text.getDrawingRect(bounds)
        offsetDescendantRectToMyCoords(text, bounds)
        val isRtl = layoutDirection == LAYOUT_DIRECTION_RTL
        val left = if (isRtl) 0 else bounds.left
        val right = if (isRtl) bounds.right else width
        if (right <= left) return
        linePaint.color = palette.dividerColor.toArgb()
        canvas.drawRect(left.toFloat(), (height - cell).toFloat(), right.toFloat(), height.toFloat(), linePaint)
    }
}
