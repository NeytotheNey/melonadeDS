package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.CacheDrawScope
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
    val center = listOf(Offset(width / 2, height / 2))
    if (right <= inset || bottom <= inset) return center
    val longestCut = minOf(width, height)
    // Moving a diagonal in by the inset moves where it meets a side by the inset times the square root of two
    val rightLimit = width - topRight.coerceIn(0f, longestCut) - inset * SQRT_2
    val leftLimit = height - bottomLeft.coerceIn(0f, longestCut) - inset * SQRT_2
    val box = listOf(Offset(inset, inset), Offset(right, inset), Offset(right, bottom), Offset(inset, bottom))
    return box.cutWhere(rightLimit) { it.x - it.y }.cutWhere(leftLimit) { it.y - it.x }.distinct().ifEmpty { center }
}

/** The part of this convex outline where [distance] is at most [limit]. */
private inline fun List<Offset>.cutWhere(limit: Float, distance: (Offset) -> Float): List<Offset> {
    val kept = mutableListOf<Offset>()
    forEachIndexed { index, from ->
        val to = this[(index + 1) % size]
        val fromDistance = distance(from)
        val toDistance = distance(to)
        if (fromDistance <= limit) kept += from
        if ((fromDistance <= limit) != (toDistance <= limit)) {
            val part = (limit - fromDistance) / (toDistance - fromDistance)
            kept += Offset(from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part)
        }
    }
    return kept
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
    val fillPath = if (shape.isCut && fill.alpha > 0f) shape.path(size, this, layoutDirection) else null
    val drawBorder = borderDrawing(border, shape, borderWidth, borderInset)
    onDrawBehind {
        if (fillPath != null) drawPath(fillPath, fill) else if (fill.alpha > 0f) drawRect(fill)
        drawBorder()
    }
}

/** The border of [terminalBox], drawn over the content. */
internal fun Modifier.terminalFrameOver(border: Color, borderWidth: Dp = 1.dp): Modifier = drawWithCache {
    val drawBorder = borderDrawing(border, TerminalCutShape.None, borderWidth, 0.dp)
    onDrawWithContent {
        drawContent()
        drawBorder()
    }
}

private fun CacheDrawScope.borderDrawing(color: Color, shape: TerminalCutShape, width: Dp, borderInset: Dp): DrawScope.() -> Unit {
    val stroke = Stroke(linePx(width))
    val inset = borderInset.toPx().roundToInt() + stroke.width / 2
    val boxSize = Size(size.width - 2 * inset, size.height - 2 * inset)
    if (color.alpha == 0f || boxSize.width <= 0f || boxSize.height <= 0f) return {}
    if (!shape.isCut) return { drawRect(color, Offset(inset, inset), boxSize, style = stroke) }
    val path = shape.path(size, this, layoutDirection, inset)
    return { drawPath(path, color, style = stroke) }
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
fun Modifier.terminalDashedDivider(color: Color, startInset: Dp = 0.dp): Modifier = drawWithCache {
    val stroke = linePx()
    val dash = linePx(DASH)
    val dashes = PathEffect.dashPathEffect(floatArrayOf(dash, dash))
    val y = size.height - stroke / 2
    val inset = startInset.toPx()
    val isRtl = layoutDirection == LayoutDirection.Rtl
    val start = Offset(if (isRtl) size.width - inset else inset, y)
    val end = Offset(if (isRtl) 0f else size.width, y)
    onDrawBehind {
        if (inset < size.width) drawLine(color, start, end, stroke, pathEffect = dashes)
    }
}

/** A dashed line across the width [modifier] gives it, for between groups and beside their labels. */
@Composable
fun TerminalDashedLine(modifier: Modifier = Modifier, color: Color = TerminalTheme.colors.line) {
    Spacer(modifier.fillMaxWidth().height(1.dp).terminalDashedDivider(color))
}
