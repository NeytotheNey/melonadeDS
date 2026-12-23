package me.magnum.melonds.ui.settings.rows

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.util.AttributeSet
import android.view.Gravity
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.LinearLayout
import androidx.annotation.ColorInt
import androidx.appcompat.widget.AppCompatTextView
import androidx.core.view.isNotEmpty
import me.magnum.melonds.ui.common.terminal.terminalCaps
import kotlin.math.ceil

private const val SEGMENT_GAP_DP = 5f
private const val SWATCH_GAP_DP = 8f
private const val SEGMENT_PADDING_DP = 13f
private const val SWATCH_PADDING_DP = 6f
private const val SWATCH_HEIGHT_DP = 80f
private const val PICKED_SWATCH_LINE_DP = 2f

/** Widths that fill [room]: the [wanted] ones and an equal share of the rest, or less where names can wrap, down to their longest words in [least]. */
internal fun boxWidths(wanted: List<Int>, least: List<Int>, room: Int): List<Int> {
    val spare = room - wanted.sum()
    if (spare >= 0) return wanted.map { it + spare / wanted.size }
    val spareOverLeast = room - least.sum()
    // Too narrow even for the longest words
    if (spareOverLeast < 0) return List(wanted.size) { room / wanted.size }
    val wrappable = (wanted.sum() - least.sum()).coerceAtLeast(1)
    return wanted.indices.map { least[it] + (wanted[it] - least[it]) * spareOverLeast / wrappable }
}

/** All values of a list setting side by side, one of them picked: a box with its name each, or a swatch of its color over the name. */
class TerminalChoicesView(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs), RowPart {

    private var ink: RowInk? = null
    private var hasSwatches = false

    init {
        isBaselineAligned = false
    }

    /** Shows [labels] with number [picked] picked, and with a swatch over each one if there are [swatches]; a tap calls [onPick]. */
    fun show(labels: List<String>, picked: Int, swatches: List<Int>?, onPick: (Int) -> Unit) {
        if (childCount != labels.size || hasSwatches != (swatches != null)) {
            hasSwatches = swatches != null
            removeAllViews()
            repeat(labels.size) { addView(ChoiceBox(context), boxLayoutParams(isFirst = it == 0)) }
        }
        labels.forEachIndexed { index, label ->
            val box = getChildAt(index) as ChoiceBox
            box.show(label, index == picked, swatches?.getOrNull(index))
            box.setOnClickListener { onPick(index) }
            // For touch only: the row takes the keys
            box.isFocusable = false
            box.isEnabled = isEnabled
        }
        ink?.let(::applyInk)
    }

    // Swatches are equally wide; the boxes get their widths when they are measured
    private fun boxLayoutParams(isFirst: Boolean) = LayoutParams(0, LayoutParams.MATCH_PARENT, if (hasSwatches) 1f else 0f).apply {
        if (!isFirst) marginStart = dpPx(if (hasSwatches) SWATCH_GAP_DP else SEGMENT_GAP_DP)
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        if (!hasSwatches && isNotEmpty()) shareWidth(widthMeasureSpec)
        super.onMeasure(widthMeasureSpec, heightMeasureSpec)
    }

    private fun shareWidth(widthMeasureSpec: Int) {
        val boxes = List(childCount) { getChildAt(it) as ChoiceBox }
        val wanted = boxes.map { it.widthFor(it.text.toString()) }
        val room = MeasureSpec.getSize(widthMeasureSpec) - (childCount - 1) * dpPx(SEGMENT_GAP_DP)
        val widths = when {
            MeasureSpec.getMode(widthMeasureSpec) == MeasureSpec.EXACTLY || wanted.sum() > room -> {
                boxWidths(wanted, boxes.map { box -> box.text.split(' ').maxOf { box.widthFor(it) } }, room.coerceAtLeast(0))
            }
            else -> wanted
        }
        boxes.forEachIndexed { index, box -> box.layoutParams.width = widths[index] }
    }

    override fun applyInk(ink: RowInk) {
        this.ink = ink
        for (index in 0 until childCount) (getChildAt(index) as ChoiceBox).applyInk(ink)
    }

    override fun getAccessibilityClassName(): CharSequence = "android.widget.RadioGroup"

    override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
        super.onInitializeAccessibilityNodeInfo(info)
        @Suppress("DEPRECATION") // Its replacement needs API 30
        info.collectionInfo = AccessibilityNodeInfo.CollectionInfo.obtain(1, childCount, false, AccessibilityNodeInfo.CollectionInfo.SELECTION_MODE_SINGLE)
    }
}

private class ChoiceBox(context: Context) : AppCompatTextView(context) {

    private var isPicked = false
    @ColorInt private var swatch: Int? = null
    private var ink: RowInk? = null
    private val paint = Paint()

    fun show(label: String, isPicked: Boolean, @ColorInt swatch: Int?) {
        this.isPicked = isPicked
        this.swatch = swatch
        text = label.terminalCaps()
        contentDescription = label
        if (swatch != null) {
            useMonoFont(12f)
            gravity = Gravity.BOTTOM or Gravity.START
            minHeight = dpPx(SWATCH_HEIGHT_DP)
            val padding = dpPx(SWATCH_PADDING_DP)
            setPadding(padding, padding, padding, padding)
        } else {
            useMonoFont(13f, LABEL_SPACING_EM)
            gravity = Gravity.CENTER
            minHeight = dpPx(CONTROL_HEIGHT_DP)
            setPadding(dpPx(SEGMENT_PADDING_DP), 0, dpPx(SEGMENT_PADDING_DP), 0)
        }
    }

    /** The width of the box with [label] on one line. */
    fun widthFor(label: String): Int = ceil(getPaint().measureText(label)).toInt() + paddingLeft + paddingRight

    fun applyInk(ink: RowInk) {
        this.ink = ink
        setTextColor(if (!isPicked) ink.boxText else if (swatch != null) ink.value else ink.onSelected)
        invalidate()
    }

    override fun drawableStateChanged() {
        super.drawableStateChanged()
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        ink?.let { drawBox(canvas, it) }
        super.onDraw(canvas)
    }

    private fun drawBox(canvas: Canvas, ink: RowInk) {
        val color = swatch
        val isFilled = isPicked && color == null
        if (isFilled || isPressed) {
            paint.color = if (isFilled) ink.selected else ink.pressed
            canvas.drawRect(0f, 0f, width.toFloat(), height.toFloat(), paint)
        }
        if (color != null) {
            paint.color = color
            val padding = dpPx(SWATCH_PADDING_DP).toFloat()
            val textHeight = layout?.height ?: 0
            canvas.drawRect(padding, padding, width - padding, height - 2 * padding - textHeight, paint)
        }
        if (!isFilled) {
            paint.color = if (isPicked) ink.value else ink.box
            canvas.drawFrame(width, height, if (isPicked) dpPx(PICKED_SWATCH_LINE_DP).toFloat() else linePx, 0f, paint)
        }
    }

    override fun getAccessibilityClassName(): CharSequence = "android.widget.RadioButton"

    @Suppress("DEPRECATION") // isChecked's replacement needs API 36
    override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
        super.onInitializeAccessibilityNodeInfo(info)
        info.isCheckable = true
        info.isChecked = isPicked
    }
}
