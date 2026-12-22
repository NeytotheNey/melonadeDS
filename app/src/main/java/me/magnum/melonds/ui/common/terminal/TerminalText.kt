package me.magnum.melonds.ui.common.terminal

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.tween
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.layout.layout
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.text
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.TextLayoutResult
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.constrainHeight
import androidx.compose.ui.unit.constrainWidth
import androidx.compose.ui.unit.dp
import kotlin.math.roundToInt

/** Plain text, cut with an ellipsis at [maxLines]. */
@Composable
fun TerminalText(
    text: String,
    modifier: Modifier = Modifier,
    style: TextStyle = TerminalTheme.typography.mono14,
    color: Color = TerminalTheme.colors.text,
    maxLines: Int = Int.MAX_VALUE,
    minLines: Int = 1,
    textAlign: TextAlign = TextAlign.Unspecified,
) {
    BasicText(text, modifier, style.copy(color = color, textAlign = textAlign), overflow = TextOverflow.Ellipsis, maxLines = maxLines, minLines = minLines)
}

/** One line of Jersey 10 near [size], drawn as given and smaller if the room is too small; its height is the letters' own plus one font pixel above and below. */
@Composable
fun TerminalBigText(text: String, size: Dp, modifier: Modifier = Modifier, color: Color = TerminalTheme.colors.ink, spacing: Dp = 0.dp) {
    BigLine(text, size, modifier, spacing) { line -> drawBig(line, color, 0f) }
}

private const val DEFAULT_FRINGE = 0.42f
private const val SHEAR_STEPS = 4
private val ShearEasing = terminalSteps(SHEAR_STEPS)

/** A big title cut in two, its halves [offset] left and right of the middle with a colored fringe; with full effects they slip out of line once. */
@Composable
fun ShearedTitle(text: String, offset: Dp, modifier: Modifier = Modifier, size: Dp = 168.dp, color: Color = TerminalTheme.colors.shearInk, fringe: Dp = offset * DEFAULT_FRINGE, spacing: Dp = 6.dp) {
    val colors = TerminalTheme.colors
    val shears = rememberTerminalMotion().shears
    var slipped by rememberSaveable { mutableStateOf(false) }
    val progress = remember { Animatable(if (slipped || !shears) 1f else 0f) }
    LaunchedEffect(shears) {
        slipped = true
        if (shears) progress.animateTo(1f, tween(TerminalMotion.SHEAR_MS, easing = ShearEasing)) else progress.snapTo(1f)
    }
    BigLine(text, size, modifier.semantics { heading() }, spacing, sideRoom = offset) { line ->
        val room = offset.toPx().roundToInt()
        val shift = (room * progress.value).roundToInt()
        val fringePx = fringe.toPx().roundToInt()
        val hinge = bigTop(line) + (1 + CAPITAL_FONT_PIXELS / 2) * line.fontPixel
        clipRect(top = -this.size.height, bottom = hinge) {
            if (fringePx > 0) drawBig(line, colors.shearLeft, (room - shift + fringePx).toFloat())
            drawBig(line, color, (room - shift).toFloat())
        }
        clipRect(top = hinge, bottom = 2 * this.size.height) {
            if (fringePx > 0) drawBig(line, colors.shearRight, (room + shift - fringePx).toFloat())
            drawBig(line, color, (room + shift).toFloat())
        }
    }
}

// Jersey 10's capitals are 10 font pixels tall and its small letters reach 2 below them
private const val CAPITAL_FONT_PIXELS = 10
private const val DESCENDER_FONT_PIXELS = 2

/** The font pixels a line of [text] is tall: its letters and one more above and below. */
internal fun bigBoxFontPixels(text: String): Int = CAPITAL_FONT_PIXELS + 2 + if (text.any { it.isLowerCase() }) DESCENDER_FONT_PIXELS else 0

internal class MeasuredLine(val layout: TextLayoutResult, val fontPixel: Int, val height: Int, val room: Int) {
    val width get() = layout.size.width + room
}

/** A line that fits its constraints, with [sideRoom] kept free on both sides and [endRoom] px at the end for a font pixel size and line height. */
@Composable
internal fun BigLine(
    text: String,
    size: Dp,
    modifier: Modifier,
    spacing: Dp,
    sideRoom: Dp = 0.dp,
    endRoom: Density.(fontPixel: Int, height: Int) -> Int = { _, _ -> 0 },
    draw: DrawScope.(MeasuredLine) -> Unit,
) {
    val measurer = rememberTextMeasurer()
    var line by remember { mutableStateOf<MeasuredLine?>(null) }
    Spacer(
        modifier
            .semantics { this.text = AnnotatedString(text) }
            .layout { measurable, constraints ->
                val sides = 2 * sideRoom.toPx().roundToInt()
                val measured = measurer.fitLine(text, size, spacing, constraints, layoutDirection, this) { fontPixel, height -> sides + endRoom(fontPixel, height) }
                val width = constraints.constrainWidth(measured.width)
                val height = constraints.constrainHeight(measured.height)
                val placeable = measurable.measure(Constraints.fixed(width, height))
                layout(width, height) {
                    line = measured
                    placeable.place(0, 0)
                }
            }
            .drawBehind { line?.let { drawInRoom(it, draw) } },
    )
}

/** Draws [line], cut at the edges only where even its smallest size doesn't fit, since accents reach over the top of a line that does. */
private fun DrawScope.drawInRoom(line: MeasuredLine, draw: DrawScope.(MeasuredLine) -> Unit) {
    val fitsWidth = line.width <= size.width
    val fitsHeight = line.height <= size.height
    if (fitsWidth && fitsHeight) {
        draw(line)
    } else {
        clipRect(top = if (fitsHeight) -size.height else 0f, bottom = if (fitsHeight) 2 * size.height else size.height) { draw(line) }
    }
}

/** Measures [text] with whole font pixels, taking fewer device pixels for each until it and the [room] beside it fit [constraints]. */
private fun TextMeasurer.fitLine(
    text: String,
    size: Dp,
    spacing: Dp,
    constraints: Constraints,
    layoutDirection: LayoutDirection,
    density: Density,
    room: (fontPixel: Int, height: Int) -> Int,
): MeasuredLine {
    val wanted = terminalFontPixel(size.value, density.density)
    val spacingPx = with(density) { spacing.toPx() }
    val boxFontPixels = bigBoxFontPixels(text)
    var fontPixel = if (constraints.hasBoundedHeight) minOf(wanted, constraints.maxHeight / boxFontPixels).coerceAtLeast(1) else wanted
    while (true) {
        val style = bigStyle(density, fontPixel, (spacingPx * fontPixel / wanted).roundToInt().toFloat())
        val layout = measure(AnnotatedString(text), style, softWrap = false, maxLines = 1, layoutDirection = layoutDirection, density = density)
        val height = boxFontPixels * fontPixel
        val roomPx = room(fontPixel, constraints.constrainHeight(height))
        val maxWidth = if (constraints.hasBoundedWidth) (constraints.maxWidth - roomPx).coerceAtLeast(0) else Int.MAX_VALUE
        if (layout.size.width <= maxWidth || fontPixel == 1) return MeasuredLine(layout, fontPixel, height, roomPx)
        fontPixel = minOf(fontPixel - 1, (fontPixel.toLong() * maxWidth / layout.size.width).toInt()).coerceAtLeast(1)
    }
}

/** The top of the line's box, centered on whole pixels when the space is taller. */
private fun DrawScope.bigTop(line: MeasuredLine): Float = ((size.height.toInt() - line.height) / 2).toFloat()

/** Draws [line] in [color], [x] to the right of where it starts, which is the right edge less its width in right-to-left layouts. */
internal fun DrawScope.drawBig(line: MeasuredLine, color: Color, x: Float) {
    val baseline = bigTop(line) + (CAPITAL_FONT_PIXELS + 1) * line.fontPixel
    val left = if (layoutDirection == LayoutDirection.Rtl) size.width - line.width else 0f
    drawText(line.layout, color, Offset(left + x, baseline - line.layout.firstBaseline))
}
