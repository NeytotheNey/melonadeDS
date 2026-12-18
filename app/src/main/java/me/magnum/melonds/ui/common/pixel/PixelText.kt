package me.magnum.melonds.ui.common.pixel

import androidx.annotation.FontRes
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Shadow
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import kotlin.math.ceil
import kotlin.math.roundToInt

// The one place the pixel font is chosen
@FontRes
internal val PIXEL_FONT = R.font.jersey10_regular
private val PixelFontFamily = FontFamily(Font(PIXEL_FONT))

// Jersey 10 draws on a grid of 75 font units in a 1400-unit em, so a size of n * 1400 / 75 px makes each font pixel n device pixels
internal const val UNITS_PER_EM = 1400f
internal const val UNITS_PER_FONT_PIXEL = 75f
// Its ascent and descent, 15 and 5 font pixels, make a line 20 font pixels tall
internal const val LINE_FONT_PIXELS = 20f

/** The size and letter spacing of the spaced capitals of group labels, also drawn by Views. */
internal val CAPS_SIZE = 16.dp
internal val WIDE_SPACING = 2.dp

/** The pixel font size nearest [sizePx] at which one font pixel is a whole number of device pixels. */
internal fun snappedPixelFontPx(sizePx: Float): Float {
    val devicePixelsPerFontPixel = (sizePx * UNITS_PER_FONT_PIXEL / UNITS_PER_EM).roundToInt().coerceAtLeast(1)
    return devicePixelsPerFontPixel * UNITS_PER_EM / UNITS_PER_FONT_PIXEL
}

/** [spacingPx] in whole device pixels, at least one. */
internal fun snappedLetterSpacingPx(spacingPx: Float): Float = spacingPx.roundToInt().coerceAtLeast(1).toFloat()

/** The pixel UI's text styles, sized in dp rather than sp so the pixel font keeps its grid at any font scale, then snapped to it. */
@Immutable
class PixelTypography internal constructor(density: Density) {
    val big = style(density, 32.dp, WIDE_SPACING)
    val title = style(density, 24.dp)
    val label = style(density, 20.dp)
    val body = style(density, 18.dp)
    val small = style(density, 16.dp)
    val caps = style(density, CAPS_SIZE, WIDE_SPACING)

    private companion object {
        val SPACING = 1.dp

        fun style(density: Density, size: Dp, spacing: Dp = SPACING): TextStyle {
            return with(density) {
                TextStyle(fontFamily = PixelFontFamily, fontSize = snappedPixelFontPx(size.toPx()).toSp(), letterSpacing = snappedLetterSpacingPx(spacing.toPx()).toSp())
            }
        }
    }
}

/** The cells tall a tile must be: at least [minCells], and enough for [lines] stacked on its face at this density's snapped text sizes. */
@Composable
fun pixelTileCells(minCells: Int, vararg lines: TextStyle): Int {
    val density = LocalDensity.current
    val cell = density.pixelCellPx()
    val textPx = lines.sumOf { with(density) { ceil(it.fontSize.toPx() * LINE_FONT_PIXELS * UNITS_PER_FONT_PIXEL / UNITS_PER_EM).toInt() } }
    val tileChromeCells = 2 * (FOCUS_MARGIN + 1) + LIP
    return maxOf(minCells, (textPx + cell - 1) / cell + tileChromeCells)
}

/** Text in [ink] with its hard one-cell drop shadow. */
@Composable
fun PixelText(
    text: String,
    modifier: Modifier = Modifier,
    style: TextStyle = PixelTheme.typography.body,
    ink: PixelInk = LocalPixelInk.current,
    maxLines: Int = Int.MAX_VALUE,
    minLines: Int = 1,
    textAlign: TextAlign = TextAlign.Unspecified,
) {
    val cell = currentPixelCellPx().toFloat()
    // A zero blur radius gives a hard-edged shadow
    val shadow = ink.shadow?.let { Shadow(it, Offset(cell, cell), 0f) }
    BasicText(text, modifier, style.copy(color = ink.color, shadow = shadow, textAlign = textAlign), overflow = TextOverflow.Ellipsis, maxLines = maxLines, minLines = minLines)
}
