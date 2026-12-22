package me.magnum.melonds.ui.common.crest

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.tween
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.State
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import me.magnum.melonds.domain.model.rom.Rom
import kotlin.math.abs
import kotlin.math.pow
import kotlin.math.roundToInt

private const val HUE_BINS = 24
// A pixel below this chroma is near grey, near black or near white
private const val MIN_CHROMA = 40
private const val MIN_SATURATION = 0.2f
private const val MIN_VALUE = 48
private const val MIN_ALPHA = 128
// An icon needs a color on at least one pixel in this many, so that a stray pixel doesn't decide
private const val PIXELS_PER_COLORED_PIXEL = 64

private const val MIN_CONTRAST = 7.0
// The relative luminance of #0a0a0a, the ink on a tinted ground
private const val INK_LUMINANCE = 0.00304
private const val LIGHTNESS_STEP = 0.01f

/** The tints of games whose icon has no color; each keeps the contrast [readableTint] gives. */
internal val FALLBACK_TINTS = longArrayOf(
    0xFFFF7468, 0xFFFF9D2E, 0xFFFFD23D, 0xFFF4F03A, 0xFF8FF06A, 0xFF3FE0C0,
    0xFF5FD8FF, 0xFF7FB2FF, 0xFFA99BFF, 0xFFC98BFF, 0xFFFF8FC7, 0xFFE0A95C,
).map { it.toInt() }

/** A game's tint as an ARGB color: its icon's, from [iconTint], else one that always goes with [seed]. */
fun gameTint(iconTint: Int?, seed: String): Int = iconTint ?: FALLBACK_TINTS[seed.hashCode().mod(FALLBACK_TINTS.size)]

/** The strongest color in an icon's ARGB [pixels], light enough to read; null when the icon has none. */
fun iconTint(pixels: IntArray): Int? = strongestColor(pixels)?.let(::readableTint)

/** The mean color of the hue range with the most chroma, over all pixels that have a color. */
internal fun strongestColor(pixels: IntArray): Int? {
    val weights = LongArray(HUE_BINS)
    val reds = LongArray(HUE_BINS)
    val greens = LongArray(HUE_BINS)
    val blues = LongArray(HUE_BINS)
    var coloredPixels = 0
    for (pixel in pixels) {
        if (pixel ushr 24 < MIN_ALPHA) continue
        val red = pixel shr 16 and 0xFF
        val green = pixel shr 8 and 0xFF
        val blue = pixel and 0xFF
        val value = maxOf(red, green, blue)
        val chroma = value - minOf(red, green, blue)
        if (value < MIN_VALUE || chroma < MIN_CHROMA || chroma < value * MIN_SATURATION) continue

        val bin = (hue(red, green, blue, value, chroma) * HUE_BINS / 6).toInt().coerceAtMost(HUE_BINS - 1)
        weights[bin] += chroma.toLong()
        reds[bin] += red.toLong() * chroma
        greens[bin] += green.toLong() * chroma
        blues[bin] += blue.toLong() * chroma
        coloredPixels++
    }
    if (coloredPixels == 0 || coloredPixels < pixels.size / PIXELS_PER_COLORED_PIXEL) return null

    // A bin counts with its two neighbors, so a color on the border of two bins isn't split
    fun LongArray.around(bin: Int) = this[(bin - 1).mod(HUE_BINS)] + this[bin] + this[(bin + 1).mod(HUE_BINS)]
    val best = (0 until HUE_BINS).maxBy { weights.around(it) }
    val weight = weights.around(best)
    return argb((reds.around(best) / weight).toInt(), (greens.around(best) / weight).toInt(), (blues.around(best) / weight).toInt())
}

/** [color] made lighter until it has a contrast of 7:1 on black and under #0a0a0a letters. */
internal fun readableTint(color: Int): Int {
    val channels = intArrayOf(color shr 16 and 0xFF, color shr 8 and 0xFF, color and 0xFF)
    val ownLightness = (channels.max() + channels.min()) / 510f
    var lightness = ownLightness
    var tint = color
    while (!isReadable(tint) && lightness < 1f) {
        lightness = (lightness + LIGHTNESS_STEP).coerceAtMost(1f)
        tint = withLightness(channels, ownLightness, lightness)
    }
    return tint
}

/** The color of [channels] at another HSL lightness, with its hue and saturation kept. */
private fun withLightness(channels: IntArray, from: Float, to: Float): Int {
    fun chromaRange(lightness: Float) = 1 - abs(2 * lightness - 1)
    val scale = if (chromaRange(from) > 0f) chromaRange(to) / chromaRange(from) else 0f
    val (red, green, blue) = channels.map { ((to + (it / 255f - from) * scale) * 255).roundToInt().coerceIn(0, 255) }
    return argb(red, green, blue)
}

/** WCAG relative luminance, from 0 for black to 1 for white. */
internal fun luminance(color: Int): Double {
    fun linear(channel: Int): Double {
        val value = channel / 255.0
        return if (value <= 0.04045) value / 12.92 else ((value + 0.055) / 1.055).pow(2.4)
    }
    return 0.2126 * linear(color shr 16 and 0xFF) + 0.7152 * linear(color shr 8 and 0xFF) + 0.0722 * linear(color and 0xFF)
}

// The ink is lighter than black, so a tint that passes with it also passes on black
private fun isReadable(color: Int) = (luminance(color) + 0.05) / (INK_LUMINANCE + 0.05) >= MIN_CONTRAST

/** From 0 up to 6, with red at 0, green at 2 and blue at 4. */
private fun hue(red: Int, green: Int, blue: Int, value: Int, chroma: Int): Float {
    val hue = when (value) {
        red -> (green - blue).toFloat() / chroma
        green -> (blue - red).toFloat() / chroma + 2
        else -> (red - green).toFloat() / chroma + 4
    }
    return if (hue < 0) hue + 6 else hue
}

private fun argb(red: Int, green: Int, blue: Int) = (0xFF shl 24) or (red shl 16) or (green shl 8) or blue

/** The tint of [rom]: right from the first frame when [cachedTint] has it, else [placeholder] until [loadTint] gives it, then one fade. */
@Composable
fun rememberGameTint(
    rom: Rom,
    cachedTint: (Rom) -> Int?,
    loadTint: suspend (Rom) -> Int,
    placeholder: Color,
    fadeMillis: Int = 120,
): State<Color> {
    val seed = crestSeed(rom)
    val currentPlaceholder by rememberUpdatedState(placeholder)
    val cached = remember(rom.uri, seed) { cachedTint(rom) }
    val tint = remember(rom.uri, seed) { mutableStateOf(cached) }
    val fade = remember(rom.uri, seed) { Animatable(if (cached == null) 0f else 1f) }
    if (cached == null) {
        LaunchedEffect(rom.uri, seed) {
            tint.value = loadTint(rom)
            fade.animateTo(1f, tween(fadeMillis))
        }
    }
    return remember(rom.uri, seed) {
        derivedStateOf {
            val color = tint.value?.let { Color(it) } ?: currentPlaceholder
            // A mix goes through another color space, so the final tint is not left to it
            if (fade.value == 1f) color else lerp(currentPlaceholder, color, fade.value)
        }
    }
}
