package me.magnum.melonds.ui.settings.rows

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.text.TextUtils
import android.util.AttributeSet
import android.view.Gravity
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import androidx.annotation.ColorInt
import androidx.appcompat.widget.AppCompatTextView
import androidx.core.view.isVisible
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW_BACK
import me.magnum.melonds.ui.common.terminal.terminalCaps

private const val ARROW_DP = 18f
private const val VALUE_DP = 13f
private const val VALUE_MAX_LINES = 3
private const val CELL_BAR_DP = 6f
private const val CELL_DP = 14f
private const val CELL_GAP_DP = 2f
private const val SPENT_ARROW_ALPHA = 0.4f
/** The width of a selector or slider that stands beside its title. */
internal const val WIDE_CONTROL_DP = 288f

/** The exact width of a wide control: all of an exact spec, else its own width as far as there is room. */
internal fun View.wideControlSpec(widthMeasureSpec: Int): Int {
    val room = View.MeasureSpec.getSize(widthMeasureSpec)
    val width = when (View.MeasureSpec.getMode(widthMeasureSpec)) {
        View.MeasureSpec.EXACTLY -> room
        View.MeasureSpec.AT_MOST -> minOf(room, dpPx(WIDE_CONTROL_DP))
        else -> dpPx(WIDE_CONTROL_DP)
    }
    return View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY)
}

/** A list setting's value between two arrow boxes that step it; the value itself leaves the touch to the row, which shows all values. */
class TerminalSelectorView(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs), RowPart {

    private val previous = ArrowBox(context, TERMINAL_ARROW_BACK)
    private val next = ArrowBox(context, TERMINAL_ARROW)
    private val value = AppCompatTextView(context).apply {
        useMonoFont(VALUE_DP)
        gravity = Gravity.CENTER
        maxLines = VALUE_MAX_LINES
        ellipsize = TextUtils.TruncateAt.END
    }
    private val scale = ScaleView(context)
    private val paint = Paint()
    @ColorInt private var frame = 0

    init {
        setWillNotDraw(false)
        isBaselineAligned = false
        minimumHeight = dpPx(CONTROL_HEIGHT_DP)
        val middle = LinearLayout(context).apply {
            orientation = VERTICAL
            gravity = Gravity.CENTER
            minimumHeight = dpPx(CONTROL_HEIGHT_DP)
            setPadding(dpPx(6f), dpPx(4f), dpPx(6f), dpPx(4f))
            addView(value, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
            addView(scale, LayoutParams(LayoutParams.MATCH_PARENT, dpPx(CELL_BAR_DP)).apply { topMargin = dpPx(4f) })
        }
        addView(previous, LayoutParams(dpPx(CONTROL_HEIGHT_DP), LayoutParams.MATCH_PARENT))
        addView(middle, LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f).apply { gravity = Gravity.CENTER_VERTICAL })
        addView(next, LayoutParams(dpPx(CONTROL_HEIGHT_DP), LayoutParams.MATCH_PARENT))
    }

    /** Shows [text] as the value of [label], number [index] of [count], with a cell for each value if it [isScale]; [onStep] gets whether to go to the next one. */
    fun show(label: String, text: String, index: Int, count: Int, isScale: Boolean, onStep: (isNext: Boolean) -> Unit) {
        value.text = text.terminalCaps()
        value.contentDescription = text
        scale.isVisible = isScale && index >= 0
        scale.show(index + 1, count)
        setUpArrow(previous, context.getString(R.string.terminal_previous_value, label), count > 0 && index != 0) { onStep(false) }
        setUpArrow(next, context.getString(R.string.terminal_next_value, label), index < count - 1) { onStep(true) }
    }

    private fun setUpArrow(arrow: View, description: String, hasValue: Boolean, onClick: () -> Unit) {
        arrow.contentDescription = description
        arrow.setOnClickListener { onClick() }
        // For touch only: the row takes the keys
        arrow.isFocusable = false
        arrow.isEnabled = isEnabled && hasValue
        arrow.alpha = if (hasValue) 1f else SPENT_ARROW_ALPHA
    }

    override fun applyInk(ink: RowInk) {
        frame = ink.box
        previous.applyInk(ink)
        next.applyInk(ink)
        value.setTextColor(ink.value)
        scale.setColors(ink.selected, ink.cellOff)
        invalidate()
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) = super.onMeasure(wideControlSpec(widthMeasureSpec), heightMeasureSpec)

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        paint.color = frame
        val line = linePx
        canvas.drawFrame(width, height, line, 0f, paint)
        // The arrow boxes are as wide on either side, so the layout direction makes no difference
        val arrow = dpPx(CONTROL_HEIGHT_DP).toFloat()
        canvas.drawRect(arrow - line, 0f, arrow, height.toFloat(), paint)
        canvas.drawRect(width - arrow, 0f, width - arrow + line, height.toFloat(), paint)
    }
}

/** A small bar with one cell for each value, centered under the value. */
private class ScaleView(context: Context) : View(context) {

    private val paint = Paint()
    private var lit = 0
    private var total = 0
    @ColorInt private var on = 0
    @ColorInt private var off = 0

    fun show(lit: Int, total: Int) {
        this.lit = lit
        this.total = total
        invalidate()
    }

    fun setColors(@ColorInt on: Int, @ColorInt off: Int) {
        this.on = on
        this.off = off
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val gap = dpPx(CELL_GAP_DP)
        val barWidth = minOf(width, total * dpPx(CELL_DP) + (total - 1) * gap)
        canvas.drawCells((width - barWidth) / 2, 0, barWidth, height, lit, total, gap, isRtl, paint, on, off)
    }
}

/** An arrow that steps the value, filled while a finger is on it. */
private class ArrowBox(context: Context, arrow: String) : AppCompatTextView(context) {

    @ColorInt private var pressedFill = 0

    init {
        useMonoFont(ARROW_DP)
        text = arrow
        gravity = Gravity.CENTER
    }

    fun applyInk(ink: RowInk) {
        pressedFill = ink.pressed
        setTextColor(ink.boxText)
    }

    override fun drawableStateChanged() {
        super.drawableStateChanged()
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        if (isPressed) canvas.drawColor(pressedFill)
        super.onDraw(canvas)
    }

    override fun getAccessibilityClassName(): CharSequence = Button::class.java.name
}
