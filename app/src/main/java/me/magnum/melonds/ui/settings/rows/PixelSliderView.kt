package me.magnum.melonds.ui.settings.rows

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.View
import me.magnum.melonds.ui.common.pixel.PixelPalette
import me.magnum.melonds.ui.common.pixel.cellAndroidBitmap
import kotlin.math.roundToInt

// Sizes in cells: the track's length and the knob, which is as tall as the switch's knob with its ring
private const val SLIDER_COLUMNS = 64
private const val SLIDER_ROWS = 8
private const val KNOB_WIDTH = 6
// The knob's middle can go from this far from either end of the track
private const val KNOB_REACH = 4
// Extra cells above and below that still take the touch
private const val TOUCH_ROWS = 4

/** A pixel slider for [value] from [valueFrom] to [valueTo] in steps of [step]; the row's key handling moves it with the D-pad. */
class PixelSliderView(context: Context, attrs: AttributeSet?) : View(context, attrs) {

    var palette: PixelPalette? = null
        set(value) {
            if (field == value) return
            field = value
            invalidate()
        }

    /** Whether the row has its accent band, on which the fill takes the band's ink so it stays visible. */
    var banded = false
        set(value) {
            if (field == value) return
            field = value
            invalidate()
        }

    var valueFrom = 0
        private set
    var valueTo = 1
        private set
    private var step = 1

    var value = 0
        set(value) {
            val clamped = value.coerceIn(valueFrom, valueTo)
            if (field == clamped) return
            field = clamped
            invalidate()
        }

    /** Called with each new value the player drags to. */
    var onValueChange: ((Int) -> Unit)? = null

    /** Called with true when a drag starts and false when it ends. */
    var onTrackingChange: ((Boolean) -> Unit)? = null

    private var bitmap: Bitmap? = null
    private var bitmapKey: Any? = null
    private var valueBeforeDrag = 0

    fun setRange(from: Int, to: Int, step: Int) {
        valueFrom = from
        valueTo = to.coerceAtLeast(from + 1)
        this.step = step.coerceAtLeast(1)
        value = value
        invalidate()
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val cell = cellPx
        setMeasuredDimension(resolveSize(SLIDER_COLUMNS * cell, widthMeasureSpec), resolveSize((SLIDER_ROWS + 2 * TOUCH_ROWS) * cell, heightMeasureSpec))
    }

    @SuppressLint("ClickableViewAccessibility") // The row is the accessible control, with the D-pad keys
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (!isEnabled) return false
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                // Not a scroll of the list or a tap on the row
                parent?.requestDisallowInterceptTouchEvent(true)
                valueBeforeDrag = value
                onTrackingChange?.invoke(true)
                dragTo(event.x)
            }
            MotionEvent.ACTION_MOVE -> dragTo(event.x)
            MotionEvent.ACTION_UP -> {
                dragTo(event.x)
                onTrackingChange?.invoke(false)
            }
            // The gesture went elsewhere, so its position means nothing: back to the value before the drag
            MotionEvent.ACTION_CANCEL -> {
                if (value != valueBeforeDrag) {
                    value = valueBeforeDrag
                    onValueChange?.invoke(value)
                }
                onTrackingChange?.invoke(false)
            }
        }
        return true
    }

    private fun dragTo(x: Float) {
        val cell = cellPx
        val left = trackLeft(cell)
        var fraction = ((x - left) / cell - KNOB_REACH) / (SLIDER_COLUMNS - 2 * KNOB_REACH)
        if (layoutDirection == LAYOUT_DIRECTION_RTL) fraction = 1f - fraction
        val steps = (fraction.coerceIn(0f, 1f) * (valueTo - valueFrom) / step).roundToInt()
        val newValue = (valueFrom + steps * step).coerceIn(valueFrom, valueTo)
        if (newValue != value) {
            value = newValue
            onValueChange?.invoke(newValue)
        }
    }

    private fun trackLeft(cell: Int) = floorToCell((width - SLIDER_COLUMNS * cell) / 2, cell)

    override fun onDraw(canvas: Canvas) {
        val palette = palette ?: return
        val cell = cellPx
        var fraction = (value - valueFrom).toFloat() / (valueTo - valueFrom)
        if (layoutDirection == LAYOUT_DIRECTION_RTL) fraction = 1f - fraction
        val knob = KNOB_REACH + (fraction * (SLIDER_COLUMNS - 2 * KNOB_REACH)).roundToInt()
        val fill = if (banded) palette.accent.ink else palette.accent.base
        // The filled side is the one toward the smaller values
        val fillsLeft = layoutDirection != LAYOUT_DIRECTION_RTL
        val key = listOf(palette, knob, fill, fillsLeft)
        val cells = bitmap?.takeIf { bitmapKey == key } ?: sliderBitmap(knob, palette, fill, fillsLeft).also {
            bitmap = it
            bitmapKey = key
        }
        canvas.drawCells(cells, trackLeft(cell), floorToCell((height - SLIDER_ROWS * cell) / 2, cell), cell)
    }
}

// A thin track, filled up to the knob, and the switch's knob: outlined with cut corners, lit like a tile's glint, shaded right and bottom
private fun sliderBitmap(knob: Int, palette: PixelPalette, fill: Int, fillsLeft: Boolean): Bitmap {
    val tiles = palette.tiles
    val knobLeft = knob - KNOB_WIDTH / 2
    val knobRight = knobLeft + KNOB_WIDTH - 1
    return cellAndroidBitmap(SLIDER_COLUMNS, SLIDER_ROWS) { x, y ->
        if (x in knobLeft..knobRight) {
            val edgeX = x == knobLeft || x == knobRight
            val edgeY = y == 0 || y == SLIDER_ROWS - 1
            when {
                edgeX && edgeY -> Color.TRANSPARENT
                edgeX || edgeY -> tiles.outline
                x == knobRight - 1 || y == SLIDER_ROWS - 2 -> tiles.shadow
                else -> tiles.glint
            }
        } else if (y in 3..4 && x in 1..SLIDER_COLUMNS - 2) {
            if ((x < knob) == fillsLeft) fill else tiles.lip
        } else {
            Color.TRANSPARENT
        }
    }
}
