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

/** One line of Jersey 10 in capitals near [size], drawn smaller if the room is too small; its height is the letters' plus one font pixel above and below. */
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
        val room = linePx(offset)
        val shift = (room * progress.value).roundToInt()
        val fringePx = linePx(fringe)
        val hinge = bigTop(line) + BIG_BOX_FONT_PIXELS / 2 * line.fontPixel
        clipRect(left = -fringePx, right = this.size.width + fringePx, top = -this.size.height, bottom = hinge) {
            drawBig(line, colors.shearLeft, room - shift + fringePx)
            drawBig(line, color, room - shift)
        }
        clipRect(left = -fringePx, right = this.size.width + fringePx, top = hinge, bottom = 2 * this.size.height) {
            drawBig(line, colors.shearRight, room + shift - fringePx)
            drawBig(line, color, room + shift)
        }
    }
}

// Jersey 10's capitals are 10 font pixels tall; the box adds one above and one below
private const val CAPITAL_FONT_PIXELS = 10
private const val BIG_BOX_FONT_PIXELS = CAPITAL_FONT_PIXELS + 2

private class MeasuredLine(val layout: TextLayoutResult, val fontPixel: Int) {
    val width get() = layout.size.width
    val height get() = BIG_BOX_FONT_PIXELS * fontPixel
}

@Composable
private fun BigLine(text: String, size: Dp, modifier: Modifier, spacing: Dp, sideRoom: Dp = 0.dp, draw: DrawScope.(MeasuredLine) -> Unit) {
    val measurer = rememberTextMeasurer()
    var line by remember { mutableStateOf<MeasuredLine?>(null) }
    Spacer(
        modifier
            .semantics { this.text = AnnotatedString(text) }
            .layout { measurable, constraints ->
                val sides = if (sideRoom > 0.dp) 2 * linePx(sideRoom).toInt() else 0
                val measured = measurer.fitLine(text, size, spacing, constraints, sides, this)
                val width = constraints.constrainWidth(measured.width + sides)
                val height = constraints.constrainHeight(measured.height)
                val placeable = measurable.measure(Constraints.fixed(width, height))
                layout(width, height) {
                    line = measured
                    placeable.place(0, 0)
                }
            }
            .drawBehind { line?.let { draw(it) } },
    )
}

/** Measures [text] with whole font pixels, taking fewer device pixels for each until it fits [constraints] less [sides]. */
private fun TextMeasurer.fitLine(text: String, size: Dp, spacing: Dp, constraints: Constraints, sides: Int, density: Density): MeasuredLine {
    val wanted = terminalFontPixel(size.value, density.density)
    val spacingPx = with(density) { spacing.toPx() }
    val maxWidth = if (constraints.hasBoundedWidth) constraints.maxWidth - sides else Int.MAX_VALUE
    var fontPixel = if (constraints.hasBoundedHeight) minOf(wanted, constraints.maxHeight / BIG_BOX_FONT_PIXELS).coerceAtLeast(1) else wanted
    while (true) {
        val style = bigStyle(density, fontPixel, (spacingPx * fontPixel / wanted).roundToInt().toFloat())
        val layout = measure(AnnotatedString(text), style, softWrap = false, maxLines = 1, layoutDirection = LayoutDirection.Ltr, density = density)
        if (layout.size.width <= maxWidth || fontPixel == 1) return MeasuredLine(layout, fontPixel)
        fontPixel = minOf(fontPixel - 1, (fontPixel.toLong() * maxWidth / layout.size.width).toInt()).coerceAtLeast(1)
    }
}

/** The top of the line's box, centered on whole pixels when the space is taller. */
private fun DrawScope.bigTop(line: MeasuredLine): Float = ((size.height.toInt() - line.height) / 2).toFloat()

private fun DrawScope.drawBig(line: MeasuredLine, color: Color, x: Float) {
    val baseline = bigTop(line) + (CAPITAL_FONT_PIXELS + 1) * line.fontPixel
    drawText(line.layout, color, Offset(x, baseline - line.layout.firstBaseline))
}
