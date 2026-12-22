package me.magnum.melonds.ui.settings.rows

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.View
import me.magnum.melonds.ui.common.terminal.cellCount
import me.magnum.melonds.ui.common.terminal.litCellCount
import kotlin.math.roundToInt

private const val MAX_CELLS = 24
private const val BAR_DP = 12f
private const val CELL_GAP_DP = 2f
// Taller than the bar, so a finger finds it
private const val TOUCH_HEIGHT_DP = 32f
// Within this from either end of the bar the value is the end's
private const val REACH_DP = 8f

/** The value nearest [fraction] of the way from [from] to [to], in whole steps of [step] from [from]. */
internal fun sliderValueAt(fraction: Float, from: Int, to: Int, step: Int): Int {
    val steps = (fraction.coerceIn(0f, 1f) * (to - from) / step).roundToInt()
    return (from + steps * step).coerceIn(from, to)
}

/** A bar of whole cells for [value] from [valueFrom] to [valueTo] in steps of [step]; the row's key handling moves it with the D-pad. */
class TerminalSliderView(context: Context, attrs: AttributeSet?) : View(context, attrs), RowPart {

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

    private var valueBeforeDrag = 0
    private var ink: RowInk? = null
    private val paint = Paint()

    fun setRange(from: Int, to: Int, step: Int) {
        valueFrom = from
        valueTo = to.coerceAtLeast(from + 1)
        this.step = step.coerceAtLeast(1)
        value = value
        invalidate()
    }

    override fun applyInk(ink: RowInk) {
        this.ink = ink
        invalidate()
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        setMeasuredDimension(MeasureSpec.getSize(wideControlSpec(widthMeasureSpec)), resolveSize(dpPx(TOUCH_HEIGHT_DP), heightMeasureSpec))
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
        val reach = dpPx(REACH_DP)
        val fraction = (x - reach) / (width - 2 * reach).coerceAtLeast(1)
        val newValue = sliderValueAt(if (isRtl) 1f - fraction else fraction, valueFrom, valueTo, step)
        if (newValue != value) {
            value = newValue
            onValueChange?.invoke(newValue)
        }
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val ink = ink ?: return
        val total = valueTo - valueFrom
        val cells = cellCount((total + step - 1) / step, MAX_CELLS)
        val barHeight = dpPx(BAR_DP)
        canvas.drawCells(0, (height - barHeight) / 2, width, barHeight, litCellCount(value - valueFrom, total, cells), cells, dpPx(CELL_GAP_DP), isRtl, paint, ink.selected, ink.cellOff)
    }
}
