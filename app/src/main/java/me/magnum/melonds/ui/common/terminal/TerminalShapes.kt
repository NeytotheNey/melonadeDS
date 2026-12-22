package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Outline
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import kotlin.math.roundToInt

internal const val SQRT_2 = 1.4142135f

/** The width of a line in whole device pixels, at least one; also for Views. */
internal fun terminalLinePx(widthDp: Float, density: Float): Float = (widthDp * density).roundToInt().coerceAtLeast(1).toFloat()

internal fun Density.linePx(width: Dp = 1.dp): Float = terminalLinePx(width.value, density)

/** The corners, clockwise from the top left, of a box with 45 degree cuts at its top right and bottom left, moved in by [inset] on every side; also for Views. */
internal fun cutCornerPoints(width: Float, height: Float, topRight: Float, bottomLeft: Float, inset: Float = 0f): List<Offset> {
    val right = width - inset
    val bottom = height - inset
    val longestCut = minOf(right, bottom) - inset
    // A diagonal moved in by the inset meets the moved sides closer to the corner
    fun insetCut(cut: Float) = (cut - inset * (2 - SQRT_2)).coerceIn(0f, longestCut.coerceAtLeast(0f))
    val rightCut = insetCut(topRight)
    val leftCut = insetCut(bottomLeft)
    return listOf(
        Offset(inset, inset),
        Offset(right - rightCut, inset),
        Offset(right, inset + rightCut),
        Offset(right, bottom),
        Offset(inset + leftCut, bottom),
        Offset(inset, bottom - leftCut),
    ).distinct()
}

/** A box with its top end and bottom start corners cut at 45 degrees; the cuts swap sides in right-to-left layouts. */
@Immutable
data class TerminalCutShape(val topEnd: Dp, val bottomStart: Dp = 0.dp) : Shape {
    internal val isCut get() = topEnd > 0.dp || bottomStart > 0.dp

    internal fun path(size: Size, density: Density, layoutDirection: LayoutDirection, inset: Float = 0f): Path {
        val points = with(density) { cutCornerPoints(size.width, size.height, topEnd.toPx(), bottomStart.toPx(), inset) }
        return Path().apply {
            points.forEachIndexed { index, point ->
                val x = if (layoutDirection == LayoutDirection.Rtl) size.width - point.x else point.x
                if (index == 0) moveTo(x, point.y) else lineTo(x, point.y)
            }
            close()
        }
    }

    override fun createOutline(size: Size, layoutDirection: LayoutDirection, density: Density): Outline {
        return if (isCut) Outline.Generic(path(size, density, layoutDirection)) else Outline.Rectangle(Rect(Offset.Zero, size))
    }

    companion object {
        /** No cut corners. */
        val None = TerminalCutShape(0.dp)
    }
}

/** Draws a flat [fill] and a [border] of whole pixels in [shape], diagonals included, the border [borderInset] in from the edge; it doesn't clip. */
fun Modifier.terminalBox(
    fill: Color = Color.Transparent,
    border: Color = Color.Transparent,
    shape: TerminalCutShape = TerminalCutShape.None,
    borderWidth: Dp = 1.dp,
    borderInset: Dp = 0.dp,
): Modifier = drawWithCache {
    val stroke = linePx(borderWidth)
    val inset = borderInset.toPx().roundToInt() + stroke / 2
    val fillPath = if (shape.isCut && fill.alpha > 0f) shape.path(size, this, layoutDirection) else null
    val borderPath = if (shape.isCut && border.alpha > 0f) shape.path(size, this, layoutDirection, inset) else null
    val borderSize = Size(size.width - 2 * inset, size.height - 2 * inset)
    val hasRoom = borderSize.width > 0f && borderSize.height > 0f
    onDrawBehind {
        if (fillPath != null) drawPath(fillPath, fill) else if (fill.alpha > 0f) drawRect(fill)
        if (border.alpha > 0f && hasRoom) {
            if (borderPath != null) drawPath(borderPath, border, style = Stroke(stroke)) else drawRect(border, Offset(inset, inset), borderSize, style = Stroke(stroke))
        }
    }
}

/** A 1px box around [content] with optional cut corners; it neither clips nor pads. */
@Composable
fun TerminalPanel(
    modifier: Modifier = Modifier,
    shape: TerminalCutShape = TerminalCutShape.None,
    fill: Color = Color.Transparent,
    border: Color = TerminalTheme.colors.line,
    borderWidth: Dp = 1.dp,
    content: @Composable BoxScope.() -> Unit,
) {
    Box(modifier.terminalBox(fill, border, shape, borderWidth), content = content)
}

private val DASH = 3.dp

/** Draws a dashed line at the bottom edge, from [startInset] in to the end edge. */
fun Modifier.terminalDashedDivider(color: Color, startInset: Dp = 0.dp): Modifier = drawBehind { drawDashes(color, startInset.toPx()) }

private fun DrawScope.drawDashes(color: Color, startInset: Float) {
    val stroke = linePx()
    val dash = linePx(DASH)
    val y = size.height - stroke / 2
    val isRtl = layoutDirection == LayoutDirection.Rtl
    val start = if (isRtl) size.width - startInset else startInset
    val end = if (isRtl) 0f else size.width
    if (startInset < size.width) drawLine(color, Offset(start, y), Offset(end, y), stroke, pathEffect = PathEffect.dashPathEffect(floatArrayOf(dash, dash)))
}

/** A dashed line across the width [modifier] gives it, for between groups and beside their labels. */
@Composable
fun TerminalDashedLine(modifier: Modifier = Modifier, color: Color = TerminalTheme.colors.line) {
    Spacer(modifier.fillMaxWidth().height(1.dp).terminalDashedDivider(color))
}
