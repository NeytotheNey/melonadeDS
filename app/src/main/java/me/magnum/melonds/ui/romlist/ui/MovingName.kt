package me.magnum.melonds.ui.romlist.ui

import android.graphics.Paint
import android.graphics.Rect
import android.graphics.Typeface
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Fill
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalFontFamilyResolver
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.text.TextLayoutResult
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.flow.collectLatest
import me.magnum.melonds.ui.common.terminal.bigStyle
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalBigFontPx
import java.text.Normalizer
import kotlin.math.ceil

/** Between the end of a name and the start of its next copy. */
private val COPY_GAP = 70.dp
/** What a name moves in a second. */
private val SPEED = 40.dp
private val OUTLINE = 2.dp

/** How far a game's name has moved, which lasts as long as its picture. */
@Stable
internal class NameScroll {
    private var distance by mutableFloatStateOf(0f)

    /** For the draw phase, as it changes with every frame. */
    fun offset(period: Float): Float = distance.mod(period)

    /** Moves on by [speed] px a second until it is canceled. */
    suspend fun run(speed: Float, period: Float) {
        var last = withFrameNanos { it }
        while (true) {
            withFrameNanos { now ->
                distance = movedOn(distance, now - last, speed, period)
                last = now
            }
        }
    }
}

/** The way [offset] goes on in [nanos] at [speed] px a second, starting over after each [period]. */
internal fun movedOn(offset: Float, nanos: Long, speed: Float, period: Float): Float = (offset + nanos / 1e9f * speed).mod(period)

/** How many copies of a name, each [period] after the last, leave no hole in a column [height] tall while they move down by up to one period. */
internal fun copiesFor(height: Float, period: Float): Int = ceil(height / period).toInt() + 1

/** [name] from the bottom edge up with letters about as tall as [letters] is wide, at the start edge, moving down without an end; it stands at its start without full effects, and where it is while [isPaused] or out of use. */
@Composable
internal fun MovingName(name: String, letters: Dp, scroll: NameScroll, isPaused: () -> Boolean, isOutline: Boolean, color: () -> Color, modifier: Modifier) {
    val line = rememberNameLine(name, letters)
    val density = LocalDensity.current
    val period = line.layout.size.width + with(density) { COPY_GAP.toPx() }
    val moves = rememberTerminalMotion().scrolls
    if (moves) ScrollEffect(scroll, with(density) { SPEED.toPx() }, period, isPaused)
    Box(modifier.width(with(density) { (line.rise + line.depth).toDp() } + OUTLINE * 2).clipToBounds()) {
        // The layer moves what it has drawn once, and nothing around it draws again
        Spacer(
            Modifier
                .fillMaxSize()
                .graphicsLayer { translationY = if (moves) scroll.offset(period) else 0f }
                .drawBehind { drawCopies(line, period, isOutline, color()) },
        )
    }
}

/** Runs [scroll] while the library is the window in use and not [isPaused]. */
@Composable
private fun ScrollEffect(scroll: NameScroll, speed: Float, period: Float, isPaused: () -> Boolean) {
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val windowInfo = LocalWindowInfo.current
    val currentIsPaused by rememberUpdatedState(isPaused)
    LaunchedEffect(scroll, speed, period, lifecycle, windowInfo) {
        lifecycle.repeatOnLifecycle(Lifecycle.State.RESUMED) {
            // A dialog has a window of its own, which takes the focus
            snapshotFlow { windowInfo.isWindowFocused && !currentIsPaused() }.collectLatest { runs -> if (runs) scroll.run(speed, period) }
        }
    }
}

private fun DrawScope.drawCopies(line: NameLine, period: Float, isOutline: Boolean, color: Color) {
    val stroke = linePx(OUTLINE)
    val edge = if (isOutline) stroke / 2 else 0f
    // At a left edge the letters touch it with their tops, and at a right one with the lowest part of any, so that no tail is cut off
    val left = if (layoutDirection == LayoutDirection.Ltr) edge else size.width - line.depth - edge
    repeat(copiesFor(size.height, period)) { copy ->
        // Turned to the left, the letters' tops point left in either layout direction
        translate(left, top = size.height - copy * period) {
            rotate(-90f, pivot = Offset.Zero) {
                drawText(line.layout, color, Offset(0f, line.baseline - line.layout.firstBaseline), drawStyle = if (isOutline) Stroke(stroke) else Fill)
            }
        }
    }
}

/** A name laid out on one line, how far below its letters' tops its baseline and its lowest part are, and how far above them its highest one, as a bracket's. */
private class NameLine(val layout: TextLayoutResult, val baseline: Float, val depth: Float, val rise: Float)

@Composable
private fun rememberNameLine(name: String, letters: Dp): NameLine {
    val measurer = rememberTextMeasurer(cacheSize = 1)
    val density = LocalDensity.current
    val style = remember(density) { bigStyle(density, 1) }
    val typeface by LocalFontFamilyResolver.current.resolve(style.fontFamily)
    return remember(name, letters, style, typeface) {
        with(density) {
            val room = letters.toPx()
            val plain = Normalizer.normalize(name, Normalizer.Form.NFD).replace(MARKS, "")
            // Brackets and commas don't count here, or they would shrink the letters
            val letterInk = inkOf(plain.replace(NOT_LETTERS, "").ifEmpty { plain }, typeface as? Typeface)
            val fit = fitWord(room, letterInk.top, letterInk.bottom)
            val ink = inkOf(plain, typeface as? Typeface)
            val nameStyle = style.copy(fontSize = fit.fontPx.toSp(), lineHeight = TextUnit.Unspecified)
            val layout = measurer.measure(name, nameStyle, softWrap = false, maxLines = 1, layoutDirection = LayoutDirection.Ltr, density = this)
            NameLine(layout, fit.baseline, fit.depth(ink.bottom), fit.rise(ink.top))
        }
    }
}

private const val CAPITAL_FONT_PIXELS = 10
// How much more than capitals the pixel font's letters may reach above and below, as a Q's tail does
private const val TAIL_SHARE = 0.12f
private val MARKS = Regex("\\p{M}+")
private val NOT_LETTERS = Regex("[^\\p{L}\\p{N}]+")

/** The text size of a name, and how far its baseline is from where its letters' tops may reach. */
internal data class WordFit(val fontPx: Float, val baseline: Float, val isPixelFont: Boolean) {
    /** How far below the letters' tops something ends that reaches [inkBottom] below the baseline at 1 px of text size. */
    fun depth(inkBottom: Float): Float = baseline + inkBottom.coerceAtLeast(0f) * fontPx

    /** How far above the letters' tops something starts that reaches [inkTop] above the baseline at 1 px of text size. */
    fun rise(inkTop: Float): Float = (inkTop * fontPx - baseline).coerceAtLeast(0f)
}

/** Fits letters into a column [room] px wide, going by the ink above and below the baseline at 1 px of text size: capitals of the pixel font get whole font pixels, and another font's letters all of the room. */
internal fun fitWord(room: Float, inkTop: Float, inkBottom: Float): WordFit {
    val pixelCapitals = CAPITAL_FONT_PIXELS / terminalBigFontPx(1)
    if (inkTop + inkBottom <= pixelCapitals * (1 + 2 * TAIL_SHARE)) {
        val fontPixel = (room / CAPITAL_FONT_PIXELS).toInt().coerceAtLeast(1)
        return WordFit(terminalBigFontPx(fontPixel), (CAPITAL_FONT_PIXELS * fontPixel).toFloat(), isPixelFont = true)
    }
    val fontPx = room / (inkTop + inkBottom)
    return WordFit(fontPx, inkTop * fontPx, isPixelFont = false)
}

private const val INK_TEXT_PX = 200f

/** How far the ink of a text goes above and below its baseline at 1 px of text size. */
private class Ink(val top: Float, val bottom: Float)

/** Measures [text] in the fonts Android takes for letters that [typeface] lacks. */
private fun inkOf(text: String, typeface: Typeface?): Ink {
    val paint = Paint().apply {
        textSize = INK_TEXT_PX
        this.typeface = typeface
    }
    val bounds = Rect().also { paint.getTextBounds(text, 0, text.length, it) }
    return Ink(-bounds.top / INK_TEXT_PX, bounds.bottom / INK_TEXT_PX)
}
