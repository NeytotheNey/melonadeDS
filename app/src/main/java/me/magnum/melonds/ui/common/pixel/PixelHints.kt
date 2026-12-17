package me.magnum.melonds.ui.common.pixel

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.ImageBitmap
import me.magnum.melonds.ui.common.view.PixelColors
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.common.view.PixelMask
import android.graphics.Color as AndroidColor

private const val BADGE_INSET = 2

/** The controller hints along the bottom, which wrap to a second line on narrow screens rather than squeezing the last ones. */
@Composable
fun PixelHintRow(modifier: Modifier = Modifier, hints: @Composable () -> Unit) {
    FlowRow(
        modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(cellsDp(8)),
        verticalArrangement = Arrangement.spacedBy(cellsDp(2)),
        itemVerticalAlignment = Alignment.CenterVertically,
    ) {
        hints()
    }
}

/** What the buttons drawn by [badges] do. */
@Composable
fun PixelHint(label: String, modifier: Modifier = Modifier, badges: @Composable () -> Unit) {
    Row(modifier, verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(2))) {
        badges()
        PixelText(label, style = PixelTheme.typography.small, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 1)
    }
}

/** The controller button [name], in the big letters if it is a single one. */
@Composable
fun PixelButtonBadge(name: String, colors: PixelColors = PixelTheme.palette.tiles) {
    val font = if (name.length == 1) PixelIcons.LETTERS else PixelIcons.SMALL_LETTERS
    PixelBadge(remember(name) { name.mapNotNull { font[it] } }, colors)
}

/** A small notched plate with [glyphs] on it, one cell apart. */
@Composable
fun PixelBadge(glyphs: List<PixelIcon>, colors: PixelColors, modifier: Modifier = Modifier) {
    val columns = glyphs.sumOf { it.width } + (glyphs.size - 1).coerceAtLeast(0) + 2 * BADGE_INSET
    val rows = (glyphs.maxOfOrNull { it.height } ?: 0) + 2 * BADGE_INSET
    val drawing = remember(glyphs, colors) { Modifier.drawCellsCentered(badgeBitmap(glyphs, colors, columns, rows)) }
    Spacer(modifier.cellSize(columns, rows).then(drawing))
}

// A notched outline around a filled face with the glyphs in ink, one cell apart
private fun badgeBitmap(glyphs: List<PixelIcon>, colors: PixelColors, columns: Int, rows: Int): ImageBitmap {
    val ink = PixelMask(columns, rows)
    var left = BADGE_INSET
    glyphs.forEach { glyph ->
        for (y in 0 until glyph.height) {
            for (x in 0 until glyph.width) {
                if (glyph[x, y]) ink[left + x, BADGE_INSET + y] = true
            }
        }
        left += glyph.width + 1
    }
    return cellBitmap(columns, rows) { x, y ->
        val isEdgeColumn = x == 0 || x == columns - 1
        val isEdgeRow = y == 0 || y == rows - 1
        when {
            isEdgeColumn && isEdgeRow -> AndroidColor.TRANSPARENT
            isEdgeColumn || isEdgeRow -> colors.outline
            ink[x, y] -> colors.ink
            else -> colors.base
        }
    }
}
