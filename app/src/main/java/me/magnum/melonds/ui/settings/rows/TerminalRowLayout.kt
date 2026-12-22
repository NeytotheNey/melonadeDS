package me.magnum.melonds.ui.settings.rows

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.util.AttributeSet
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.annotation.ColorInt
import androidx.compose.ui.graphics.toArgb
import androidx.core.view.children
import androidx.core.view.isVisible
import me.magnum.melonds.ui.common.terminal.TerminalColors

private const val TITLE_DP = 28f
private const val SUMMARY_DP = 12f
private const val VALUE_DP = 13f
private const val BAR_DP = 3f
private const val CONTROL_GAP_DP = 12f
private const val BELOW_GAP_DP = 8f
// The least room a title keeps beside a control that can also go under it
private const val MIN_TEXT_DP = 150f
private const val MENU_CUT_DP = 12f
private const val FOCUS_LINE_DP = 2f
private const val FOCUS_INSET_DP = 4f
private const val DISABLED_ALPHA = 0.4f
// A disabled row's summary often says why, so it stays readable
private const val DISABLED_SUMMARY_ALPHA = 0.65f

/** Whether a control [control] pixels wide leaves the title at least [minText] beside it. */
internal fun fitsBeside(width: Int, control: Int, gap: Int, minText: Int): Boolean = width - control - gap >= minText

/** A settings row: its first child has the texts, its second the control, which goes at the end or under the texts by [controlPlace]. */
class TerminalRowLayout(context: Context, attrs: AttributeSet?) : ViewGroup(context, attrs) {

    /** Where the control goes. */
    enum class ControlPlace {
        END,

        /** At the end, or under the texts where they would get too narrow. */
        END_OR_BELOW,
        BELOW,
    }

    var colors: TerminalColors? = null
        set(value) {
            if (field == value) return
            field = value
            refreshInk()
        }

    var controlPlace = ControlPlace.END
        set(value) {
            if (field == value) return
            field = value
            requestLayout()
        }

    /** An item of the menu beside the open page: a cut block while it is that page's, and a frame for the focus. */
    var isMenuItem = false
        set(value) {
            if (field == value) return
            field = value
            refreshInk()
        }

    var showsDivider = false
        set(value) {
            if (field == value) return
            field = value
            invalidate()
        }

    private var isActive = false
    private var isControlBelow = false
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val dividerPaint = dashedLinePaint(this)
    private val path = Path()

    private val texts: View get() = getChildAt(0)
    private val control: ViewGroup? get() = getChildAt(1) as? ViewGroup
    private val title: TextView? get() = findViewById(android.R.id.title)
    private val summary: TextView? get() = findViewById(android.R.id.summary)
    // A slider's summary is its value, beside the bar
    private val isSummaryInControl get() = summary?.parent === control

    init {
        setWillNotDraw(false)
    }

    override fun onFinishInflate() {
        super.onFinishInflate()
        title?.useBigFont(TITLE_DP)
        summary?.useMonoFont(if (isSummaryInControl) VALUE_DP else SUMMARY_DP)
    }

    /** Gives the row's parts their colors for its state again, as the preference library changes some on each bind. */
    fun refreshInk() {
        isActive = isPressed || isFocused
        applyInk()
        invalidate()
    }

    override fun drawableStateChanged() {
        super.drawableStateChanged()
        if ((isPressed || isFocused) != isActive) refreshInk()
        val alpha = if (isEnabled) 1f else DISABLED_ALPHA
        title?.alpha = alpha
        control?.alpha = alpha
        if (!isSummaryInControl) summary?.alpha = if (isEnabled) 1f else DISABLED_SUMMARY_ALPHA
    }

    override fun dispatchSetActivated(activated: Boolean) {
        super.dispatchSetActivated(activated)
        refreshInk()
    }

    private fun applyInk() {
        val colors = colors ?: return
        val ink = RowInk(colors, isActive && !isMenuItem)
        title?.setTextColor(if (isMenuItem) menuTextColor(colors) else ink.title)
        summary?.setTextColor(if (isSummaryInControl) ink.value else ink.detail)
        control?.let { applyInk(it, ink) }
    }

    @ColorInt
    private fun menuTextColor(colors: TerminalColors) = when {
        isActivated -> colors.onAccent
        isActive -> colors.ink
        else -> colors.text
    }.toArgb()

    private fun applyInk(group: ViewGroup, ink: RowInk) {
        group.children.forEach { child ->
            if (child is RowPart) child.applyInk(ink) else if (child is ViewGroup) applyInk(child, ink)
        }
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val width = MeasureSpec.getSize(widthMeasureSpec)
        val inner = (width - paddingLeft - paddingRight).coerceAtLeast(0)
        val anyHeight = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED)
        val shownControl = control?.takeIf { it.isVisible }
        var textWidth = inner
        isControlBelow = false
        if (shownControl != null) {
            val gap = dpPx(CONTROL_GAP_DP)
            if (controlPlace != ControlPlace.BELOW) {
                shownControl.measure(MeasureSpec.makeMeasureSpec(inner, MeasureSpec.AT_MOST), anyHeight)
            }
            isControlBelow = when (controlPlace) {
                ControlPlace.END -> false
                ControlPlace.END_OR_BELOW -> !fitsBeside(inner, shownControl.measuredWidth, gap, dpPx(MIN_TEXT_DP))
                ControlPlace.BELOW -> true
            }
            if (isControlBelow) {
                shownControl.measure(MeasureSpec.makeMeasureSpec(inner, MeasureSpec.EXACTLY), anyHeight)
            } else if (shownControl.measuredWidth > 0) {
                textWidth = (inner - shownControl.measuredWidth - gap).coerceAtLeast(0)
            }
        }
        texts.measure(MeasureSpec.makeMeasureSpec(textWidth, MeasureSpec.EXACTLY), anyHeight)
        val content = contentHeight(shownControl)
        setMeasuredDimension(width, maxOf(content + paddingTop + paddingBottom, suggestedMinimumHeight))
    }

    private fun contentHeight(shownControl: View?): Int = when {
        shownControl == null -> texts.measuredHeight
        isControlBelow -> texts.measuredHeight + dpPx(BELOW_GAP_DP) + shownControl.measuredHeight
        else -> maxOf(texts.measuredHeight, shownControl.measuredHeight)
    }

    override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
        val shownControl = control?.takeIf { it.isVisible }
        val room = height - paddingTop - paddingBottom
        val contentTop = paddingTop + (room - contentHeight(shownControl)) / 2
        val textsTop = if (isControlBelow) contentTop else paddingTop + (room - texts.measuredHeight) / 2
        placeChild(texts, textsTop, atStart = true)
        if (shownControl == null) return
        val controlTop = if (isControlBelow) contentTop + texts.measuredHeight + dpPx(BELOW_GAP_DP) else paddingTop + (room - shownControl.measuredHeight) / 2
        placeChild(shownControl, controlTop, atStart = isControlBelow)
    }

    private fun placeChild(child: View, top: Int, atStart: Boolean) {
        val x = if (atStart != isRtl) paddingLeft else width - paddingRight - child.measuredWidth
        child.layout(x, top, x + child.measuredWidth, top + child.measuredHeight)
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val colors = colors ?: return
        if (isMenuItem) {
            drawMenuItem(canvas, colors)
            return
        }
        if (isActive) {
            canvas.drawColor(colors.rowFill.toArgb())
            paint.color = colors.rowBar.toArgb()
            val bar = dpPx(BAR_DP).toFloat()
            val x = if (isRtl) width - bar else 0f
            canvas.drawRect(x, 0f, x + bar, height.toFloat(), paint)
        } else if (showsDivider) {
            dividerPaint.color = colors.line.toArgb()
            val y = height - linePx / 2
            canvas.drawLine(paddingLeft.toFloat(), y, (width - paddingRight).toFloat(), y, dividerPaint)
        }
    }

    private fun drawMenuItem(canvas: Canvas, colors: TerminalColors) {
        val cut = dpPx(MENU_CUT_DP).toFloat()
        val fill = if (isActivated) colors.accent else if (isPressed) colors.cellOff else null
        if (fill != null) {
            path.setCutBox(width.toFloat(), height.toFloat(), cut, 0f, isRtl)
            paint.color = fill.toArgb()
            canvas.drawPath(path, paint)
        }
        if (isFocused) {
            // Inside the filled block, else at its edge
            val line = dpPx(FOCUS_LINE_DP).toFloat()
            path.setCutBox(width.toFloat(), height.toFloat(), cut, line / 2 + if (isActivated) dpPx(FOCUS_INSET_DP) else 0, isRtl)
            paint.color = (if (isActivated) colors.onAccent else colors.ink).toArgb()
            paint.style = Paint.Style.STROKE
            paint.strokeWidth = line
            canvas.drawPath(path, paint)
            paint.style = Paint.Style.FILL
        }
    }
}
