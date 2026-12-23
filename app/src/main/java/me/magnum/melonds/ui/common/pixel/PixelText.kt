package me.magnum.melonds.ui.common.pixel

import androidx.annotation.FontRes
import me.magnum.melonds.R
import kotlin.math.roundToInt

// The one place the pixel font is chosen
@FontRes
internal val PIXEL_FONT = R.font.jersey10_regular

// Jersey 10 draws on a grid of 75 font units in a 1400-unit em, so a size of n * 1400 / 75 px makes each font pixel n device pixels
internal const val UNITS_PER_EM = 1400f
internal const val UNITS_PER_FONT_PIXEL = 75f

/** The pixel font size nearest [sizePx] at which one font pixel is a whole number of device pixels. */
internal fun snappedPixelFontPx(sizePx: Float): Float {
    val devicePixelsPerFontPixel = (sizePx * UNITS_PER_FONT_PIXEL / UNITS_PER_EM).roundToInt().coerceAtLeast(1)
    return devicePixelsPerFontPixel * UNITS_PER_EM / UNITS_PER_FONT_PIXEL
}
