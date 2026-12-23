package me.magnum.melonds.ui.common.crest

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import kotlin.math.roundToInt

/** Draws [crest] in [color], as the largest centered square that fits; [modifier] gives the size. */
@Composable
fun Crest(crest: CrestPattern, color: Color, modifier: Modifier = Modifier, secondAlpha: Float = 0.4f) {
    val paths = remember(crest) { CrestPaths(crest) }
    Canvas(modifier) {
        val side = minOf(size.width, size.height).toInt()
        if (side <= 0) return@Canvas
        paths.update(side)
        translate(((size.width - side) / 2).toInt().toFloat(), ((size.height - side) / 2).toInt().toFloat()) {
            drawPath(paths.strong, color)
            drawPath(paths.faint, color, alpha = secondAlpha)
        }
    }
}

/** The paths of a crest for the last size it was drawn at. */
private class CrestPaths(private val crest: CrestPattern) {
    val strong = Path()
    val faint = Path()
    private var side = 0

    fun update(side: Int) {
        if (side == this.side) return
        this.side = side
        val edges = crestEdges(side)
        strong.setCells(crest.strong, edges)
        faint.setCells(crest.faint, edges)
    }

    private fun Path.setCells(cells: List<CrestCell>, edges: IntArray) {
        reset()
        cells.forEach { addCell(it, edges) }
    }

    private fun Path.addCell(cell: CrestCell, edges: IntArray) {
        val left = edges[cell.column].toFloat()
        val right = edges[cell.column + 1].toFloat()
        val top = edges[cell.row].toFloat()
        val bottom = edges[cell.row + 1].toFloat()
        var isFirst = true
        for (corner in CrestCorner.entries) {
            if (corner == cell.cutCorner) continue
            val x = if (corner == CrestCorner.TOP_LEFT || corner == CrestCorner.BOTTOM_LEFT) left else right
            val y = if (corner == CrestCorner.TOP_LEFT || corner == CrestCorner.TOP_RIGHT) top else bottom
            if (isFirst) moveTo(x, y) else lineTo(x, y)
            isFirst = false
        }
        close()
    }
}

/** The cells' edges in a crest [side] pixels wide: whole pixels, so neighbors share an edge, and the same from both ends. */
internal fun crestEdges(side: Int): IntArray {
    val edges = IntArray(CrestPattern.SIZE + 1)
    for (index in 0..CrestPattern.SIZE / 2) {
        val edge = (index * side / CrestPattern.SIZE.toFloat()).roundToInt()
        edges[CrestPattern.SIZE - index] = side - edge
        edges[index] = edge
    }
    return edges
}

@Preview
@Composable
private fun CrestPreview() {
    Crest(remember { CrestPattern.of("IRAO") }, Color(0xFF7FB2FF), Modifier.size(140.dp))
}
