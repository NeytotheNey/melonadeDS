package me.magnum.melonds.ui.emulator.gbamascot

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.view.View
import android.view.accessibility.AccessibilityManager
import android.widget.Button
import androidx.compose.ui.graphics.toArgb
import androidx.core.content.getSystemService
import androidx.core.view.isInvisible
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.ui.common.terminal.terminalColors
import me.magnum.melonds.ui.common.terminal.terminalLinePx

/** The X that closes the mascot, in the Terminal look on his black; [show] brings it up for a few seconds. */
@SuppressLint("ViewConstructor") // Only made in code
internal class MascotCloseButton(context: Context, private val settingsRepository: SettingsRepository) : View(context) {
    private val density = resources.displayMetrics.density
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)

    // In steps, as a smooth fade would draw this screen at its full rate
    private val fade = object : Runnable {
        override fun run() {
            alpha -= FADE_STEP
            if (alpha > 0f) {
                postDelayed(this, FADE_STEP_MS)
            } else {
                isInvisible = true
            }
        }
    }

    init {
        isFocusable = false
        isInvisible = true
    }

    fun show() {
        removeCallbacks(fade)
        alpha = 1f
        isInvisible = false
        // Longer for a player who set a longer time to take action
        val shownTime = context.getSystemService<AccessibilityManager>()?.getRecommendedTimeoutMillis(SHOWN_MS, AccessibilityManager.FLAG_CONTENT_CONTROLS)
        postDelayed(fade, (shownTime ?: SHOWN_MS).toLong())
    }

    fun hide() {
        removeCallbacks(fade)
        isInvisible = true
    }

    override fun getAccessibilityClassName(): CharSequence = Button::class.java.name

    override fun drawableStateChanged() {
        super.drawableStateChanged()
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        // Read here, as a change of the accent makes no new button; the fade doesn't draw again
        val colors = terminalColors(dark = true, settingsRepository.getTerminalStyle().accent)
        val line = terminalLinePx(1f, density)
        val boxStart = BOX_INSET_DP * density + line / 2
        val crossStart = CROSS_INSET_DP * density
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = line
        paint.color = (if (isPressed) colors.rowBar else colors.line).toArgb()
        canvas.drawRect(boxStart, boxStart, width - boxStart, height - boxStart, paint)
        paint.strokeWidth = terminalLinePx(2f, density)
        paint.color = (if (isPressed) colors.rowTitle else colors.ink).toArgb()
        canvas.drawLine(crossStart, crossStart, width - crossStart, height - crossStart, paint)
        canvas.drawLine(crossStart, height - crossStart, width - crossStart, crossStart, paint)
    }

    companion object {
        const val SIZE_DP = 48f
        private const val BOX_INSET_DP = 8f
        private const val CROSS_INSET_DP = 18f
        private const val SHOWN_MS = 4000
        private const val FADE_STEP = 0.25f
        private const val FADE_STEP_MS = 80L
    }
}
