package me.magnum.melonds.ui.emulator.overlay

import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.util.AttributeSet
import android.util.TypedValue
import androidx.appcompat.widget.AppCompatTextView
import androidx.core.view.isGone
import me.magnum.melonds.domain.model.PerformanceOverlaySettings
import kotlin.math.roundToInt

/** The performance overlay's one line of monospace text on a rounded, see-through black background. */
class PerformanceOverlayView(context: Context, attrs: AttributeSet? = null) : AppCompatTextView(context, attrs) {

    private val backgroundShape = GradientDrawable().apply {
        cornerRadius = dp(6f)
    }

    init {
        typeface = Typeface.MONOSPACE
        // Tabular digits, so the numbers don't shift as they change
        fontFeatureSettings = "tnum"
        setTextColor(Color.WHITE)
        isSingleLine = true
        includeFontPadding = false
        setPadding(dp(9f).roundToInt(), dp(4f).roundToInt(), dp(9f).roundToInt(), dp(4f).roundToInt())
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

    private fun dp(value: Float): Float {
        return TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics)
    }
}
