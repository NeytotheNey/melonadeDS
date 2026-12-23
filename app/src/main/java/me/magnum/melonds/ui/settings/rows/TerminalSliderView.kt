package me.magnum.melonds.ui.settings.rows

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import me.magnum.melonds.ui.common.terminal.cellCount
import me.magnum.melonds.ui.common.terminal.litCellCount
import kotlin.math.abs
import kotlin.math.roundToInt

private const val MAX_CELLS = 24
private const val BAR_DP = 12f
private const val CELL_GAP_DP = 2f
// Taller than the bar, so a finger finds it
private const val TOUCH_HEIGHT_DP = 32f
// Within this from either end of the bar the value is the end's
private const val REACH_DP = 8f

/** What a touch on a slider is. */
internal enum class SliderTouch {
    /** Not moved far enough to tell; a tap if it ends here. */
    UNDECIDED,
    DRAG,

    /** The list's, for the rest of the touch. */
    SCROLL,
}

/** What a touch that moved by [dx] and [dy] is: it drags the slider only once it went further than [slop] and more sideways than up or down. */
internal fun sliderTouch(dx: Float, dy: Float, slop: Int): SliderTouch = when {
    abs(dx) <= slop && abs(dy) <= slop -> SliderTouch.UNDECIDED
    abs(dx) > abs(dy) -> SliderTouch.DRAG
    else -> SliderTouch.SCROLL
}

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

    private var touch = SliderTouch.SCROLL
    private var isTracking = false
    private var downX = 0f
    private var downY = 0f
    private var valueBeforeDrag = 0
    private val touchSlop = ViewConfiguration.get(context).scaledTouchSlop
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

    @SuppressLint("ClickableViewAccessibility") // The row is the accessible control, with the D-pad keys and a screen reader's actions
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (!isEnabled) {
            endTouch(isCommitted = false)
            return false
        }
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                downX = event.x
                downY = event.y
                touch = SliderTouch.UNDECIDED
            }
            MotionEvent.ACTION_MOVE -> {
                if (touch == SliderTouch.UNDECIDED) {
                    touch = sliderTouch(event.x - downX, event.y - downY, touchSlop)
                    if (touch == SliderTouch.DRAG) startTracking()
                }
                if (touch == SliderTouch.DRAG) dragTo(event.x)
            }
            MotionEvent.ACTION_UP -> {
                // A tap sets the value under the finger
                if (touch == SliderTouch.UNDECIDED) startTracking()
                if (isTracking) dragTo(event.x)
                endTouch(isCommitted = true)
            }
            MotionEvent.ACTION_CANCEL -> endTouch(isCommitted = false)
        }
        return true
    }

    private fun startTracking() {
        // Not a scroll of the list from here on
        parent?.requestDisallowInterceptTouchEvent(true)
        isTracking = true
        valueBeforeDrag = value
        onTrackingChange?.invoke(true)
    }

    // A gesture that went elsewhere puts back the value from before it
    private fun endTouch(isCommitted: Boolean) {
        touch = SliderTouch.SCROLL
        if (!isTracking) return
        isTracking = false
        if (!isCommitted && value != valueBeforeDrag) {
            value = valueBeforeDrag
            onValueChange?.invoke(value)
        }
        onTrackingChange?.invoke(false)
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
