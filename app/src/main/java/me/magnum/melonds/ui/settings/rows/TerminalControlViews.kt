package me.magnum.melonds.ui.settings.rows

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.util.AttributeSet
import android.view.Gravity
import android.view.View
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.Checkable
import androidx.annotation.ColorInt
import androidx.appcompat.widget.AppCompatTextView
import androidx.compose.ui.graphics.toArgb
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW
import me.magnum.melonds.ui.common.terminal.TerminalColors
import me.magnum.melonds.ui.common.terminal.terminalCaps

private const val TOGGLE_WIDTH_DP = 76f
private const val LABEL_LINE_GAP_DP = 10f
private const val GROUP_LABEL_SPACING_EM = 0.08f

/** The ON or OFF box of switch and check box rows; Checkable, so the preference sets it, and the row takes the clicks. */
class TerminalToggleView(context: Context, attrs: AttributeSet?) : AppCompatTextView(context, attrs), Checkable, RowPart {

    private var checked = false
    private var ink: RowInk? = null
    private val paint = Paint()

    init {
        useMonoFont(13f, LABEL_SPACING_EM)
        gravity = Gravity.CENTER
        minWidth = dpPx(TOGGLE_WIDTH_DP)
        minHeight = dpPx(CONTROL_HEIGHT_DP)
        updateText()
    }

    override fun applyInk(ink: RowInk) {
        this.ink = ink
        updateColors()
    }

    override fun setChecked(checked: Boolean) {
        if (this.checked == checked) return
        this.checked = checked
        updateText()
        updateColors()
    }

    override fun isChecked() = checked

    override fun toggle() {
        isChecked = !checked
    }

    private fun updateText() {
        text = context.getString(if (checked) R.string.terminal_on else R.string.terminal_off).terminalCaps()
    }

    private fun updateColors() {
        ink?.let { setTextColor(if (checked) it.onSelected else it.boxText) }
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        ink?.let {
            paint.color = if (checked) it.selected else it.box
            if (checked) canvas.drawRect(0f, 0f, width.toFloat(), height.toFloat(), paint) else canvas.drawFrame(width, height, linePx, 0f, paint)
        }
        super.onDraw(canvas)
    }

    override fun getAccessibilityClassName(): CharSequence = "android.widget.Switch"

    @Suppress("DEPRECATION") // isChecked's replacement needs API 36
    override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
        super.onInitializeAccessibilityNodeInfo(info)
        info.isCheckable = true
        info.isChecked = checked
        // The switch's own state already says on or off
        info.text = null
    }
}

/** The arrow at the end of a row that opens something; the font mirrors it in right-to-left layouts. */
class TerminalArrowView(context: Context, attrs: AttributeSet?) : AppCompatTextView(context, attrs), RowPart {

    init {
        useMonoFont(16f)
        text = TERMINAL_ARROW
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
    }

    override fun applyInk(ink: RowInk) = setTextColor(ink.detail)
}

/** The check mark of a list setting's current value. */
class TerminalCheckView(context: Context, attrs: AttributeSet?) : AppCompatTextView(context, attrs), RowPart {

    init {
        useMonoFont(16f)
        text = "\u2713"
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
    }

    override fun applyInk(ink: RowInk) = setTextColor(ink.title)
}

/** A box filled with a setting's color. */
class TerminalColorView(context: Context, attrs: AttributeSet?) : View(context, attrs), RowPart {

    @ColorInt var color = Color.TRANSPARENT
        set(value) {
            field = value
            invalidate()
        }

    @ColorInt private var frame = Color.TRANSPARENT
    private val paint = Paint()

    override fun applyInk(ink: RowInk) {
        frame = ink.box
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        canvas.drawColor(color)
        paint.color = frame
        canvas.drawFrame(width, height, linePx, 0f, paint)
    }
}

/** The label over a group of rows, with a dashed line from its text to the end. */
class TerminalGroupLabelView(context: Context, attrs: AttributeSet?) : AppCompatTextView(context, attrs) {

    private val linePaint = dashedLinePaint(this)

    init {
        useMonoFont(12f, GROUP_LABEL_SPACING_EM)
        gravity = Gravity.CENTER_VERTICAL or Gravity.START
    }

    /** Draws the label in [colors], and its text in capitals. */
    fun show(label: CharSequence?, colors: TerminalColors) {
        text = label?.toString()?.terminalCaps()
        // Screen readers spell out some words in capitals
        contentDescription = label
        setTextColor(colors.dim.toArgb())
        linePaint.color = colors.line.toArgb()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val textLayout = layout ?: return
        val lastLine = textLayout.lineCount - 1
        if (lastLine < 0) return
        val textEnd = paddingStart + textLayout.getLineWidth(lastLine) + dpPx(LABEL_LINE_GAP_DP)
        val lineEnd = (width - paddingEnd).toFloat()
        if (textEnd >= lineEnd) return
        val y = totalPaddingTop + (textLayout.getLineTop(lastLine) + textLayout.getLineBottom(lastLine)) / 2 + linePx / 2
        if (isRtl) canvas.drawLine(width - textEnd, y, width - lineEnd, y, linePaint) else canvas.drawLine(textEnd, y, lineEnd, y, linePaint)
    }
}
