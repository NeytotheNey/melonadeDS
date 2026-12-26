package me.magnum.melonds.ui.common.componentbuilders

import android.animation.ValueAnimator
import android.content.Context
import android.graphics.Canvas
import android.graphics.ColorFilter
import android.graphics.DashPathEffect
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.Rect
import android.graphics.drawable.Drawable
import android.view.animation.AnimationUtils
import me.magnum.melonds.impl.layout.dpToPixels
import kotlin.math.max
import kotlin.math.roundToInt

private const val DASH_FRACTION = 2 / 3f
// How long a dash takes to reach the place of the next one
private const val DASH_STEP_MS = 500L

/** The dashed border of a selected control, its dashes moving clockwise unless animations are off in the system. */
class SelectedBorderDrawable(context: Context) : Drawable() {
    private val dashSpacing = context.dpToPixels(12f)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        color = 0xFF88AAFF.toInt()
        strokeWidth = context.dpToPixels(2f)
    }
    private val path = Path()
    // The spacing that fits the border a whole number of times, so the dashes also match where it closes
    private var fittedSpacing = dashSpacing

    override fun onBoundsChange(bounds: Rect) {
        val inset = paint.strokeWidth / 2f
        val width = max(bounds.width() - 2 * inset, 0f)
        val height = max(bounds.height() - 2 * inset, 0f)
        val left = bounds.left + inset
        val top = bounds.top + inset
        path.reset()
        // Clockwise from the middle of the top edge, since a dash that crosses the start is cut there, which would show in a corner
        path.moveTo(left + width / 2f, top)
        path.lineTo(left + width, top)
        path.lineTo(left + width, top + height)
        path.lineTo(left, top + height)
        path.lineTo(left, top)
        path.close()
        val length = 2 * (width + height)
        fittedSpacing = if (length > 0f) length / max((length / dashSpacing).roundToInt(), 1) else dashSpacing
    }

    override fun draw(canvas: Canvas) {
        val isMoving = ValueAnimator.areAnimatorsEnabled()
        val progress = if (isMoving) AnimationUtils.currentAnimationTimeMillis() % DASH_STEP_MS / DASH_STEP_MS.toFloat() else 0f
        val dash = fittedSpacing * DASH_FRACTION
        // A growing phase moves the dashes back along the path, so it counts down
        paint.pathEffect = DashPathEffect(floatArrayOf(dash, fittedSpacing - dash), fittedSpacing * (1f - progress))
        canvas.drawPath(path, paint)
        if (isMoving) {
            // Asks for the next frame, which stops by itself once this isn't drawn anymore
            invalidateSelf()
        }
    }

    override fun setAlpha(alpha: Int) {
        paint.alpha = alpha
    }

    override fun setColorFilter(colorFilter: ColorFilter?) {
        paint.colorFilter = colorFilter
    }

    @Deprecated("Deprecated in Java")
    override fun getOpacity() = PixelFormat.TRANSLUCENT
}
