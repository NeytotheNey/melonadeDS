package me.magnum.melonds.ui.common

import android.annotation.SuppressLint
import android.content.Context
import android.content.res.Configuration
import android.graphics.Canvas
import android.graphics.Paint
import android.view.View
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.Theme
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.ui.common.terminal.TERMINAL_BIG_FONT
import me.magnum.melonds.ui.common.terminal.TerminalColors
import me.magnum.melonds.ui.common.terminal.terminalBigFontPx
import me.magnum.melonds.ui.common.terminal.terminalColors
import me.magnum.melonds.ui.romlist.splitAppName

/** The wordmark in the middle of the screen in the Terminal look, whose theme and accent it follows while it shows. */
@SuppressLint("ViewConstructor") // Only made in code
class AppNameView(context: Context, private val settingsRepository: SettingsRepository) : View(context) {
    private val name = context.getString(R.string.app_name)
    private val parts = splitAppName(name)
    private val paint = Paint().apply {
        isAntiAlias = false
        typeface = context.resources.getFont(TERMINAL_BIG_FONT)
    }
    private var colors = currentColors()
    private var scope: CoroutineScope? = null

    init {
        contentDescription = name
        setBackgroundColor(colors.ground.toArgb())
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        scope = MainScope().also {
            it.launch {
                combine(settingsRepository.observeTheme(), settingsRepository.observeTerminalStyle()) { _, _ -> }.collect { updateColors() }
            }
        }
    }

    override fun onDetachedFromWindow() {
        scope?.cancel()
        scope = null
        super.onDetachedFromWindow()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        updateColors()
    }

    private fun currentColors(): TerminalColors {
        // The app's own theme is read from the setting, as AppCompat doesn't put it on a presentation's resources
        val dark = when (settingsRepository.getTheme()) {
            Theme.LIGHT, Theme.MANILA -> false
            Theme.DARK -> true
            Theme.SYSTEM -> resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
        }
        val style = settingsRepository.getTerminalStyle()
        return terminalColors(dark, style.accent, style.manila)
    }

    private fun updateColors() {
        colors = currentColors()
        setBackgroundColor(colors.ground.toArgb())
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        paint.textSize = terminalBigFontPx(1)
        // The largest whole font pixel that keeps the name within two thirds of the width, so the letters stay on the pixel grid
        val fontPixel = (width * 2 / 3 / nameWidth()).toInt().coerceAtLeast(1)
        paint.textSize = terminalBigFontPx(fontPixel)

        val left = ((width - nameWidth()) / 2).toInt().toFloat()
        val baseline = ((height - LINE_FONT_PIXELS * fontPixel) / 2 + ASCENT_FONT_PIXELS * fontPixel).toFloat()
        // The accent is too pale for text on the light ground
        val accent = if (colors.dark) colors.accent else colors.ink
        val accentLeft = drawPart(canvas, parts.prefix, left, baseline, colors.ink)
        val suffixLeft = drawPart(canvas, parts.accent, accentLeft, baseline, accent)
        drawPart(canvas, parts.suffix, suffixLeft, baseline, colors.ink)
    }

    private fun nameWidth() = paint.measureText(parts.prefix) + paint.measureText(parts.accent) + paint.measureText(parts.suffix)

    /** Draws [text] from [left] and returns where the next part starts. */
    private fun drawPart(canvas: Canvas, text: String, left: Float, baseline: Float, color: Color): Float {
        paint.color = color.toArgb()
        canvas.drawText(text, left, baseline, paint)
        return left + paint.measureText(text)
    }

    private companion object {
        const val LINE_FONT_PIXELS = 20
        const val ASCENT_FONT_PIXELS = 15
    }
}
