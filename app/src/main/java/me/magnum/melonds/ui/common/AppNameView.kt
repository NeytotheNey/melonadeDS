package me.magnum.melonds.ui.common

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.view.View
import androidx.compose.ui.graphics.toArgb
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.PixelPaletteChoice
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.ui.common.pixel.LINE_FONT_PIXELS
import me.magnum.melonds.ui.common.pixel.PIXEL_FONT
import me.magnum.melonds.ui.common.pixel.UNITS_PER_EM
import me.magnum.melonds.ui.common.pixel.UNITS_PER_FONT_PIXEL
import me.magnum.melonds.ui.common.pixel.toPixelPalette
import me.magnum.melonds.ui.romlist.splitAppName

/** The app name in the pixel font in the middle of the screen, in the chosen menu colors, which it follows while it shows. */
@SuppressLint("ViewConstructor") // Only made in code
class AppNameView(context: Context, private val settingsRepository: SettingsRepository) : View(context) {
    private val name = context.getString(R.string.app_name)
    private val parts = splitAppName(name)
    private val paint = Paint().apply {
        isAntiAlias = false
        typeface = context.resources.getFont(PIXEL_FONT)
    }
    private var palette = settingsRepository.getPixelPalette().toPixelPalette(context)
    private var scope: CoroutineScope? = null

    init {
        contentDescription = name
        setBackgroundColor(palette.background.toArgb())
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        scope = MainScope().also {
            it.launch { settingsRepository.observePixelPalette().collect(::applyChoice) }
        }
    }

    override fun onDetachedFromWindow() {
        scope?.cancel()
        scope = null
        super.onDetachedFromWindow()
    }

    private fun applyChoice(choice: PixelPaletteChoice) {
        palette = choice.toPixelPalette(context)
        setBackgroundColor(palette.background.toArgb())
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        setFontPixel(1)
        // The largest whole font pixel that keeps the name within two thirds of the width, so the letters stay on the pixel grid
        val fontPixel = (width * 2 / 3 / nameWidth(1)).toInt().coerceAtLeast(1)
        setFontPixel(fontPixel)

        val left = ((width - nameWidth(fontPixel)) / 2).toInt().toFloat()
        val baseline = ((height - LINE_FONT_PIXELS.toInt() * fontPixel) / 2 + ASCENT_FONT_PIXELS * fontPixel).toFloat()
        // The whole shadow goes first, so no letter's shadow falls on the letter before it
        drawName(canvas, left + fontPixel, baseline + fontPixel, fontPixel) { palette.tiles.inkShadow }
        val accent = parts.prefix.length until parts.prefix.length + parts.accent.length
        drawName(canvas, left, baseline, fontPixel) { if (it in accent) palette.focus.toArgb() else palette.tiles.ink }
    }

    private fun setFontPixel(fontPixel: Int) {
        paint.textSize = fontPixel * UNITS_PER_EM / UNITS_PER_FONT_PIXEL
    }

    // One font pixel of extra space follows each letter but the last
    private fun nameWidth(fontPixel: Int) = name.indices.sumOf { letterWidth(it).toDouble() }.toFloat() + (name.length - 1) * fontPixel

    private fun letterWidth(index: Int) = paint.measureText(name, index, index + 1)

    private inline fun drawName(canvas: Canvas, left: Float, baseline: Float, fontPixel: Int, color: (Int) -> Int) {
        var x = left
        for (index in name.indices) {
            paint.color = color(index)
            canvas.drawText(name, index, index + 1, x, baseline, paint)
            x += letterWidth(index) + fontPixel
        }
    }

    private companion object {
        const val ASCENT_FONT_PIXELS = 15
    }
}
