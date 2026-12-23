package me.magnum.melonds.ui.common.terminal

import androidx.annotation.FontRes
import androidx.compose.runtime.Immutable
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.LineHeightStyle
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.em
import androidx.compose.ui.unit.sp
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.pixel.PIXEL_FONT
import me.magnum.melonds.ui.common.pixel.UNITS_PER_EM
import me.magnum.melonds.ui.common.pixel.UNITS_PER_FONT_PIXEL
import me.magnum.melonds.ui.common.pixel.snappedPixelFontPx
import java.util.Locale
import kotlin.math.roundToInt

// The one place the Terminal fonts are chosen, also for Views
@FontRes
internal val TERMINAL_BIG_FONT = PIXEL_FONT

@FontRes
internal val TERMINAL_MONO_FONT = R.font.jetbrains_mono_regular

/** Turns off JetBrains Mono's code ligatures, in the format Views and Compose share. */
internal const val TERMINAL_MONO_FEATURES = "\"calt\" 0"

/** How far mono text follows the user's font scale. */
internal const val MAX_MONO_FONT_SCALE = 1.3f

/** The size in px of [sizeDp] mono text, which follows [fontScale] up to [MAX_MONO_FONT_SCALE]. */
internal fun terminalMonoFontPx(sizeDp: Float, density: Float, fontScale: Float): Float = sizeDp * density * fontScale.coerceAtMost(MAX_MONO_FONT_SCALE)

/** The device pixels one font pixel of Jersey 10 takes near [sizeDp]; Jersey 10 ignores the font scale. */
internal fun terminalFontPixel(sizeDp: Float, density: Float): Int = (snappedPixelFontPx(sizeDp * density) * UNITS_PER_FONT_PIXEL / UNITS_PER_EM).roundToInt()

/** The size in px that draws Jersey 10 with [fontPixel] device pixels per font pixel. */
internal fun terminalBigFontPx(fontPixel: Int): Float = fontPixel * UNITS_PER_EM / UNITS_PER_FONT_PIXEL

private val BigFontFamily = FontFamily(Font(TERMINAL_BIG_FONT))
private val MonoFontFamily = FontFamily(Font(TERMINAL_MONO_FONT))

// Font pixels from line to line in wrapped titles; the font's own 20 leave them too far apart
private const val BIG_LINE_FONT_PIXELS = 17

/** The Terminal look's text styles: Jersey 10 snapped to its pixel grid, and JetBrains Mono. */
@Immutable
class TerminalTypography internal constructor(private val density: Density) {
    /** Titles of settings rows. */
    val title = big(28.dp)

    /** The wordmark and titles of narrow screens. */
    val heading = big(42.dp)

    /** A game's title beside its art. */
    val headline = big(56.dp)

    val mono12 = mono(12f)
    val mono13 = mono(13f)
    val mono14 = mono(14f)
    val mono16 = mono(16f)

    /** Jersey 10 at the size nearest [size] that keeps its pixels whole; for one line that must fit, use [TerminalBigText]. */
    fun big(size: Dp): TextStyle = bigStyle(density, terminalFontPixel(size.value, density.density))

    private fun mono(size: Float) = with(density) {
        TextStyle(fontFamily = MonoFontFamily, fontSize = terminalMonoFontPx(size, density, fontScale).toSp(), fontFeatureSettings = TERMINAL_MONO_FEATURES)
    }
}

/** Jersey 10 with [fontPixel] device pixels per font pixel. */
internal fun bigStyle(density: Density, fontPixel: Int, spacingPx: Float = 0f): TextStyle = with(density) {
    TextStyle(
        fontFamily = BigFontFamily,
        fontSize = terminalBigFontPx(fontPixel).toSp(),
        letterSpacing = if (spacingPx == 0f) 0.sp else spacingPx.toSp(),
        lineHeight = (BIG_LINE_FONT_PIXELS * fontPixel).toFloat().toSp(),
        lineHeightStyle = LineHeightStyle(LineHeightStyle.Alignment.Center, LineHeightStyle.Trim.None),
    )
}

/** The wide spacing of labels in capitals. */
fun TextStyle.spaced(em: Float = 0.06f): TextStyle = copy(letterSpacing = em.em)

/** Capitals for labels; the app's strings are English only, so the device's language must not change the letters. */
fun String.terminalCaps(): String = uppercase(Locale.ROOT)
