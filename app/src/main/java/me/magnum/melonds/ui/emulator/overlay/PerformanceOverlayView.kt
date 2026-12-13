package me.magnum.melonds.ui.emulator.overlay

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.util.AttributeSet
import android.util.TypedValue
import androidx.appcompat.widget.AppCompatTextView
import androidx.core.view.isGone
import me.magnum.melonds.domain.model.PerformanceOverlaySettings
import kotlin.math.ceil
import kotlin.math.roundToInt

/** The performance overlay's monospace text, and under it the frame time graph when it has frame times, on a rounded, see-through black background. */
class PerformanceOverlayView(context: Context, attrs: AttributeSet? = null) : AppCompatTextView(context, attrs) {

    companion object {
        // The DS's frame time, where the graph's line is; the graph's top is twice that
        private const val TARGET_FRAME_TIME_MS = 1000f / 59.8261f
        private const val GRAPH_SLOTS = PerformanceOverlaySampler.GRAPH_FRAMES
    }

    private val backgroundShape = GradientDrawable().apply {
        cornerRadius = dp(6f)
    }
    private val horizontalPaddingPx = dp(9f).roundToInt()
    private val verticalPaddingPx = dp(4f).roundToInt()
    private val graphHeightPx = dp(28f).roundToInt()
    private val graphGapPx = dp(4f).roundToInt()
    private val graphMinWidthPx = dp(96f).roundToInt()
    private val graphPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeWidth = dp(1f)
        color = PerformanceOverlayText.FPS_COLOR
    }
    private val targetLinePaint = Paint().apply {
        strokeWidth = dp(1f)
        color = Color.argb(96, 255, 255, 255)
    }
    private val graphPath = Path()
    private var frameTimesMs: FloatArray? = null

    init {
        typeface = Typeface.MONOSPACE
        // Tabular digits, so the numbers don't shift as they change
        fontFeatureSettings = "tnum"
        setTextColor(Color.WHITE)
        includeFontPadding = false
        setPadding(horizontalPaddingPx, verticalPaddingPx, horizontalPaddingPx, verticalPaddingPx)
        background = backgroundShape
        // Not focusable or clickable, so controllers, the TV remote and touches go past it
        isFocusable = false
        isFocusableInTouchMode = false
        isClickable = false
        isGone = true
    }

    fun applyStyle(textSize: PerformanceOverlaySettings.TextSize, opacityPercent: Int) {
        setTextSize(TypedValue.COMPLEX_UNIT_SP, textSize.sp)
        backgroundShape.setColor(Color.argb((opacityPercent.coerceIn(0, 100) * 255 / 100f).roundToInt(), 0, 0, 0))
    }

    /** Shows the newest frame times (ms, oldest first) as a graph under the text, or no graph with null. */
    fun setFrameTimes(frameTimesMs: FloatArray?) {
        if (frameTimesMs === this.frameTimesMs) {
            return
        }
        val isGraphShown = frameTimesMs != null
        if (isGraphShown != (this.frameTimesMs != null)) {
            // The graph is drawn in extra bottom padding, so the view stays one text view for the placement
            val graphSpace = if (isGraphShown) graphGapPx + graphHeightPx else 0
            setPadding(horizontalPaddingPx, verticalPaddingPx, horizontalPaddingPx, verticalPaddingPx + graphSpace)
            minWidth = if (isGraphShown) graphMinWidthPx + 2 * horizontalPaddingPx else 0
        }
        this.frameTimesMs = frameTimesMs
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val frameTimes = frameTimesMs ?: return
        val left = horizontalPaddingPx.toFloat()
        val right = (width - horizontalPaddingPx).toFloat()
        val bottom = (height - verticalPaddingPx).toFloat()
        val top = bottom - graphHeightPx
        val targetY = (top + bottom) / 2f
        canvas.drawLine(left, targetY, right, targetY, targetLinePaint)

        // The newest frame is at the right edge; with fewer frames than slots the graph starts further right
        val slotWidth = (right - left) / (GRAPH_SLOTS - 1)
        val firstSlot = GRAPH_SLOTS - frameTimes.size
        graphPath.rewind()
        for (i in frameTimes.indices) {
            val x = left + (firstSlot + i) * slotWidth
            val y = bottom - (frameTimes[i] / (2 * TARGET_FRAME_TIME_MS)).coerceIn(0f, 1f) * graphHeightPx
            if (i == 0) graphPath.moveTo(x, y) else graphPath.lineTo(x, y)
        }
        canvas.drawPath(graphPath, graphPaint)
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        super.onMeasure(widthMeasureSpec, heightMeasureSpec)
        if (frameTimesMs != null && text.isEmpty()) {
            // An empty text still measures one line, which a graph on its own doesn't need
            setMeasuredDimension(measuredWidth, 2 * verticalPaddingPx + graphHeightPx)
            return
        }
        // A wrapped text measures as wide as it may be; the background should end at its widest line instead
        val textLayout = layout?.takeIf { it.lineCount > 1 } ?: return
        var widestLine = 0f
        for (line in 0 until textLayout.lineCount) {
            widestLine = maxOf(widestLine, textLayout.getLineMax(line))
        }
        val width = maxOf(ceil(widestLine).toInt() + compoundPaddingLeft + compoundPaddingRight, minWidth)
        if (width < measuredWidth) {
            setMeasuredDimension(width, measuredHeight)
        }
    }

    private fun dp(value: Float): Float {
        return TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics)
    }
}
