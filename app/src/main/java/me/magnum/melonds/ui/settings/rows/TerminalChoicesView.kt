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
import me.magnum.melonds.ui.common.terminal.terminalCaps

private const val SEGMENT_GAP_DP = 5f
private const val SWATCH_GAP_DP = 8f
private const val SEGMENT_PADDING_DP = 13f
private const val SWATCH_PADDING_DP = 6f
private const val SWATCH_HEIGHT_DP = 80f
private const val PICKED_SWATCH_LINE_DP = 2f

/** All values of a list setting side by side, one of them picked: a box with its name each, or a swatch of its color over the name. */
class TerminalChoicesView(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs), RowPart {

    private var ink: RowInk? = null

    init {
        isBaselineAligned = false
    }

    /** Shows [labels] with number [picked] picked, and with a swatch over each one if there are [swatches]; a tap calls [onPick]. */
    fun show(labels: List<String>, picked: Int, swatches: List<Int>?, onPick: (Int) -> Unit) {
        if (childCount != labels.size) {
            removeAllViews()
            repeat(labels.size) { addView(ChoiceBox(context), boxLayoutParams(isFirst = it == 0, isSwatch = swatches != null)) }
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

    // Swatches are equally wide; the boxes share only the room their names leave
    private fun boxLayoutParams(isFirst: Boolean, isSwatch: Boolean) = LayoutParams(if (isSwatch) 0 else LayoutParams.WRAP_CONTENT, LayoutParams.MATCH_PARENT, 1f).apply {
        if (!isFirst) marginStart = dpPx(if (isSwatch) SWATCH_GAP_DP else SEGMENT_GAP_DP)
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
