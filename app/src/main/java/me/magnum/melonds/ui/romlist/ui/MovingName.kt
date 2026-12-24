package me.magnum.melonds.ui.romlist.ui

import android.graphics.Paint
import android.graphics.RecordingCanvas
import android.graphics.Rect
import android.graphics.RenderNode
import android.graphics.Typeface
import android.view.Choreographer
import android.view.View
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Canvas
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Fill
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalFontFamilyResolver
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.text.TextLayoutResult
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.awaitCancellation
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

/** How far a game's name has moved, which lasts as long as its picture; for the main thread only. */
internal class NameScroll {
    private var distance = 0f

    /** What shows the name: one, or two while the game wipes over itself. */
    private val layers = mutableListOf<NameLayer>()

    fun add(layer: NameLayer) {
        layers += layer
    }

    fun remove(layer: NameLayer) {
        layers -= layer
    }

    /** Where a [layer] stands that comes in now. */
    fun offset(period: Float): Float = distance.mod(period)

    /** Moves on by [speed] px a second until it is canceled, with every frame of the display and past Compose, whose own clock and state cost more than the move. */
    suspend fun run(speed: Float, period: Float) {
        val choreographer = Choreographer.getInstance()
        val onFrame = object : Choreographer.FrameCallback {
            private var last: Long? = null

            override fun doFrame(frameTimeNanos: Long) {
                last?.let {
                    distance = movedOn(distance, frameTimeNanos - it, speed, period)
                    layers.forEach { layer -> layer.moveTo(distance) }
                }
                last = frameTimeNanos
                choreographer.postFrameCallback(this)
            }
        }
        choreographer.postFrameCallback(onFrame)
        try {
            awaitCancellation()
        } finally {
            choreographer.removeFrameCallback(onFrame)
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
    val view = LocalView.current
    val layer = remember(view) { NameLayer(view) }
    DisposableEffect(scroll, layer) {
        scroll.add(layer)
        onDispose { scroll.remove(layer) }
    }
    Spacer(
        modifier.width(with(density) { (line.rise + line.depth).toDp() } + OUTLINE * 2).drawBehind {
            layer.draw(this, line, period, isOutline, color(), if (moves) scroll.offset(period) else 0f)
        },
    )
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

/** What a [NameLayer] has recorded. */
private data class NameCopies(val line: NameLine, val period: Float, val isOutline: Boolean, val color: Color, val size: Size, val layoutDirection: LayoutDirection)

/** Shows a name's copies in render nodes of its own, whose clip keeps what a move draws again to the name's column; that of a Compose layer is an outline, with which every move draws the whole window. */
internal class NameLayer(private val view: View) {
    private val column = RenderNode("name")
    private val copies = RenderNode("name copies").apply { clipToBounds = false }
    private var recorded: NameCopies? = null

    /** Draws the name [offset] px down from its start, and records it only when something else about it is new. */
    fun draw(scope: DrawScope, line: NameLine, period: Float, isOutline: Boolean, color: Color, offset: Float) {
        val canvas = scope.drawContext.canvas.nativeCanvas
        val content = NameCopies(line, period, isOutline, color, scope.size, scope.layoutDirection)
        if (!canvas.isHardwareAccelerated) {
            // A preview or a picture of the view
            scope.clipRect { translate(top = offset) { drawCopies(drawContext.canvas, content) } }
            return
        }
        if (content != recorded || !column.hasDisplayList() || !copies.hasDisplayList()) {
            val width = scope.size.width.toInt()
            val height = scope.size.height.toInt()
            copies.setPosition(0, 0, width, height)
            copies.record { scope.drawCopies(Canvas(it), content) }
            column.setPosition(0, 0, width, height)
            column.record { it.drawRenderNode(copies) }
            recorded = content
        }
        copies.translationY = offset
        canvas.drawRenderNode(column)
    }

    /** Shows the name [distance] px down from its start without drawing anything around it again. */
    fun moveTo(distance: Float) {
        val period = recorded?.period ?: return
        copies.translationY = distance.mod(period)
        // Asks for a frame and leaves the view's own drawing as it is
        view.parent?.onDescendantInvalidated(view, view)
    }
}

private inline fun RenderNode.record(draw: (RecordingCanvas) -> Unit) {
    val canvas = beginRecording()
    try {
        draw(canvas)
    } finally {
        endRecording()
    }
}

private fun DrawScope.drawCopies(canvas: Canvas, copies: NameCopies) {
    val line = copies.line
    val stroke = linePx(OUTLINE)
    val edge = if (copies.isOutline) stroke / 2 else 0f
    // At a left edge the letters touch it with their tops, and at a right one with the lowest part of any, so that no tail is cut off
    val left = if (copies.layoutDirection == LayoutDirection.Ltr) edge + line.leftShift else copies.size.width - line.depth - edge
    repeat(copiesFor(copies.size.height, copies.period)) { copy ->
        canvas.save()
        // Turned to the left, the letters' tops point left in either layout direction
        canvas.translate(left, copies.size.height - copy * copies.period)
        canvas.rotate(-90f)
        canvas.translate(0f, line.baseline - line.layout.firstBaseline)
        line.layout.multiParagraph.paint(canvas, copies.color, drawStyle = if (copies.isOutline) Stroke(stroke) else Fill)
        canvas.restore()
    }
}

/** A name laid out on one line, how far below its letters' tops its baseline and its lowest part are, how far above them its highest one is, as a bracket's, and how far from a left edge they stand. */
internal class NameLine(val layout: TextLayoutResult, val baseline: Float, val depth: Float, val rise: Float, val leftShift: Float)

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
            NameLine(layout, fit.baseline, fit.depth(ink.bottom), fit.rise(ink.top), fit.leftShift(ink.top))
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

    /** How far the letters stand from a left edge: the pixel font's always touch it, and another font's leave room for what reaches [inkTop], as its brackets would be cut off. */
    fun leftShift(inkTop: Float): Float = if (isPixelFont) 0f else rise(inkTop)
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
