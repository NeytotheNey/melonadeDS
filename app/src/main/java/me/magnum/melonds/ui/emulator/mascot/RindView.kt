package me.magnum.melonds.ui.emulator.mascot

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.os.Build
import android.os.SystemClock
import android.view.View
import androidx.compose.ui.graphics.asAndroidPath
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.graphics.vector.PathParser
import androidx.core.graphics.withSave
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import me.magnum.melonds.BuildConfig
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.ui.common.terminal.terminalAccentColor
import java.util.Locale
import kotlin.math.min
import kotlin.math.sin

/** Rind on black at 30 fps at most, or a picture that never moves when [isAnimated] is false; his ears follow the app's accent while he shows. */
@SuppressLint("ViewConstructor") // Only made in code
internal class RindView(context: Context, private val settingsRepository: SettingsRepository, private val isAnimated: Boolean) : View(context) {

    /** For a host that knows its screen can't be seen; the view goes by its own window otherwise. */
    var isHostVisible = true
        set(value) {
            field = value
            updateTicking()
        }

    private val animator = RindAnimator()
    private val placement = RindPlacement()
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
    }
    private var earColor = earColorOf(settingsRepository.getTerminalStyle())
    private var scope: CoroutineScope? = null
    private var isShownOnWindow = false
    private var isTicking = false
    private var lastTickTime = 0L

    private var framesDrawn = 0
    private var countStartTime = SystemClock.uptimeMillis()

    private val tick = object : Runnable {
        override fun run() {
            val now = SystemClock.uptimeMillis()
            animator.advance((now - lastTickTime) / 1000.0)
            lastTickTime = now
            invalidate()
            if (animator.isStill) {
                isTicking = false
            } else {
                postDelayed(this, FRAME_INTERVAL_MS)
            }
        }
    }

    init {
        setBackgroundColor(Color.BLACK)
        isFocusable = false
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.VANILLA_ICE_CREAM) {
            requestedFrameRate = MAX_FPS
        }
    }

    fun setMood(mood: RindMood) {
        animator.setMood(mood)
        updateTicking()
    }

    override fun onVisibilityAggregated(isVisible: Boolean) {
        super.onVisibilityAggregated(isVisible)
        isShownOnWindow = isVisible
        updateTicking()
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        scope = MainScope().also {
            it.launch { settingsRepository.observeTerminalStyle().collect(::updateEarColor) }
        }
    }

    override fun onDetachedFromWindow() {
        super.onDetachedFromWindow()
        scope?.cancel()
        scope = null
        isShownOnWindow = false
        updateTicking()
        if (BuildConfig.DEBUG) {
            logFrameRate(SystemClock.uptimeMillis())
        }
    }

    override fun onSizeChanged(width: Int, height: Int, oldWidth: Int, oldHeight: Int) {
        super.onSizeChanged(width, height, oldWidth, oldHeight)
        placement.fit(width, height, MAX_DRIFT_DP * resources.displayMetrics.density)
        animator.animations.bottomEdge = placement.bottomEdge
    }

    private fun updateEarColor(style: TerminalStyle) {
        val newColor = earColorOf(style)
        if (newColor != earColor) {
            earColor = newColor
            // The paused pose isn't redrawn by itself
            invalidate()
        }
    }

    private fun updateTicking() {
        val shouldTick = isAnimated && isHostVisible && isShownOnWindow && !animator.isStill
        if (shouldTick == isTicking) {
            return
        }
        isTicking = shouldTick
        if (shouldTick) {
            // The time without ticks doesn't count, so he goes on from where he stopped
            lastTickTime = SystemClock.uptimeMillis()
            post(tick)
        } else {
            removeCallbacks(tick)
        }
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val pose = animator.pose
        val scale = placement.scale
        canvas.withSave {
            translate(placement.getX(animator.clock) + scale * pose.x.toFloat(), placement.getY(animator.clock) + scale * pose.y.toFloat())
            rotate(pose.tilt.toFloat())
            scale(scale * pose.stretchX.toFloat(), scale * pose.stretchY.toFloat())
            drawPucks(this, pose)
            drawHead(this, pose)
            drawEar(this, pose.leftAngle + pose.earSpin, pose.leftGap, pose.leftTurn)
            drawEar(this, pose.rightAngle + pose.earSpin, pose.rightGap, pose.rightTurn)
            if (pose.sleep > 0) {
                drawSleep(this, pose.sleep)
            }
        }

        if (BuildConfig.DEBUG) {
            countFrame()
        }
    }

    private fun drawPucks(canvas: Canvas, pose: RindPose) {
        drawBox(canvas, -208f, -50f, 64f, 112f, 30f, Color.BLACK)
        drawBox(canvas, -194f, -36f, 50f, 84f, 18f, PUCK_COLOR)
        drawBox(canvas, 144f, -50f, 64f, 112f, 30f, Color.BLACK)
        drawBox(canvas, 144f, -36f, 50f, 84f, 18f, PUCK_COLOR)
        drawEarPuck(canvas, pose.leftAngle)
        drawEarPuck(canvas, pose.rightAngle)
    }

    private fun drawEarPuck(canvas: Canvas, earAngle: Double) {
        canvas.withSave {
            rotate(earAngle.coerceIn(-MAX_PUCK_ANGLE, MAX_PUCK_ANGLE).toFloat())
            drawBox(this, -44f, -207f, 88f, 56f, 24f, Color.BLACK)
            drawBox(this, -31f, -194f, 62f, 42f, 13f, PUCK_COLOR)
        }
    }

    private fun drawHead(canvas: Canvas, pose: RindPose) {
        paint.color = Color.BLACK
        canvas.drawCircle(0f, 0f, 183f, paint)
        paint.color = HEAD_COLOR
        canvas.drawCircle(0f, 0f, 165f, paint)
        canvas.withSave {
            translate(pose.eyesX.toFloat(), 15f + pose.eyesY.toFloat())
            scale(1f, pose.eyesOpen.toFloat())
            drawEyes(this, pose.eyes)
        }
    }

    private fun drawEyes(canvas: Canvas, eyes: RindEyes) {
        paint.color = Color.BLACK
        when (eyes) {
            RindEyes.ROUND -> {
                canvas.drawCircle(-70f, 0f, 48f, paint)
                canvas.drawCircle(70f, 0f, 48f, paint)
            }
            RindEyes.PAUSE -> {
                drawBox(canvas, -80f, -52f, 48f, 104f, 6f, Color.BLACK)
                drawBox(canvas, 32f, -52f, 48f, 104f, 6f, Color.BLACK)
            }
            RindEyes.FAST -> drawStroke(canvas, FAST_EYES, 8f, Paint.Style.FILL_AND_STROKE)
            RindEyes.HAPPY -> drawStroke(canvas, HAPPY_EYES, 26f, Paint.Style.STROKE)
            RindEyes.HALF -> canvas.drawPath(HALF_EYES, paint)
        }
    }

    private fun drawEar(canvas: Canvas, angle: Double, gap: Double, turn: Double) {
        canvas.withSave {
            rotate(angle.toFloat())
            translate(0f, -199f - gap.toFloat())
            rotate(turn.toFloat())
            drawBox(this, -60f, -236f, 120f, 236f, 60f, Color.BLACK)
            drawBox(this, -42f, -218f, 84f, 200f, 42f, earColor)
        }
    }

    /** Three Zs that grow and fade on their way up. */
    private fun drawSleep(canvas: Canvas, visibility: Double) {
        for (i in 0 until 3) {
            val way = ((animator.clock / 3 + i / 3.0) % 1).toFloat()
            val alpha = visibility.toFloat() * min(1f, way * 5) * min(1f, (1 - way) * 3)
            canvas.withSave {
                translate(70f + 130f * way + 16f * sin(6f * way), -215f - 330f * way)
                scale(0.6f + 0.9f * way, 0.6f + 0.9f * way)
                paint.color = earColor
                paint.alpha = (alpha * 255).toInt()
                drawStroke(this, SLEEP_Z, 13f, Paint.Style.STROKE)
            }
        }
    }

    private fun drawBox(canvas: Canvas, left: Float, top: Float, width: Float, height: Float, radius: Float, color: Int) {
        paint.color = color
        canvas.drawRoundRect(left, top, left + width, top + height, radius, radius, paint)
    }

    private fun drawStroke(canvas: Canvas, path: Path, width: Float, style: Paint.Style) {
        paint.style = style
        paint.strokeWidth = width
        canvas.drawPath(path, paint)
        paint.style = Paint.Style.FILL
    }

    private fun countFrame() {
        framesDrawn++
        val now = SystemClock.uptimeMillis()
        if (now - countStartTime >= LOG_INTERVAL_MS) {
            logFrameRate(now)
        }
    }

    private fun logFrameRate(now: Long) {
        val seconds = (now - countStartTime) / 1000f
        DebugLog.info(TAG, String.format(Locale.US, "drew %d frames in %.1f s, %.1f fps", framesDrawn, seconds, framesDrawn / seconds))
        framesDrawn = 0
        countStartTime = now
    }

    companion object {
        const val MAX_FPS = 30f
        private const val TAG = "RindView"
        // A little over 1000 / 30, to stay under 30 fps
        private const val FRAME_INTERVAL_MS = 34L
        private const val LOG_INTERVAL_MS = 10_000L
        private const val MAX_DRIFT_DP = 4f
        private const val MAX_PUCK_ANGLE = 50.0

        private const val HEAD_COLOR = 0xFFF6F6F1.toInt()
        private const val PUCK_COLOR = 0xFFA9A9A2.toInt()

        private val FAST_EYES = parsePath("M-102,-52L-16,0L-102,52ZM30,-52L116,0L30,52Z")
        private val HAPPY_EYES = parsePath("M-114,24C-106,-44 -34,-44 -26,24M26,24C34,-44 106,-44 114,24")
        private val HALF_EYES = parsePath("M-120,0L-20,0A50,50 0 0 1 -120,0ZM20,0L120,0A50,50 0 0 1 20,0Z")
        private val SLEEP_Z = parsePath("M-20,-20L20,-20L-20,20L20,20")

        // The same in every theme, as his ground is always black
        private fun earColorOf(style: TerminalStyle) = terminalAccentColor(style.accent).toArgb()

        private fun parsePath(data: String) = PathParser().parsePathString(data).toPath().asAndroidPath()
    }
}
