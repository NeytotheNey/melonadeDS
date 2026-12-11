package me.magnum.melonds.ui.common.pixel

import android.graphics.Color
import androidx.compose.foundation.layout.Spacer
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.graphics.ImageBitmap
import me.magnum.melonds.ui.common.view.PixelMask

private const val SWITCH_COLUMNS = 24
private const val SWITCH_ROWS = 12
private const val KNOB = 8

/** An on/off switch's look; the row it sits in handles the toggle and its semantics. */
@Composable
fun PixelSwitch(checked: Boolean, modifier: Modifier = Modifier) {
    val palette = PixelTheme.palette
    val drawing = remember(checked, palette) {
        val bitmap = switchBitmap(checked, palette)
        Modifier.drawWithCache {
            val grid = pixelGrid(size)
            onDrawBehind { drawCells(bitmap, grid) }
        }
    }
    Spacer(modifier.cellSize(SWITCH_COLUMNS, SWITCH_ROWS).then(drawing))
}

// An outlined track, accent when on, with a ringed knob lit like a tile's glint and shaded on its right and bottom
private fun switchBitmap(checked: Boolean, palette: PixelPalette): ImageBitmap {
    val tiles = palette.tiles
    val track = PixelMask(SWITCH_COLUMNS, SWITCH_ROWS)
    track.addNotchedRect(0, 0, SWITCH_COLUMNS, SWITCH_ROWS)
    val inside = track.interior()
    val knobLeft = if (checked) SWITCH_COLUMNS - 2 - KNOB else 2
    return cellBitmap(SWITCH_COLUMNS, SWITCH_ROWS) { x, y ->
        val knobX = x - knobLeft
        val knobY = y - 2
        val onKnob = knobX in 0 until KNOB && knobY in 0 until KNOB
        val onKnobRing = knobX in -1..KNOB && knobY in -1..KNOB
        when {
            !track[x, y] -> Color.TRANSPARENT
            !inside[x, y] -> tiles.outline
            onKnob -> if (knobX == KNOB - 1 || knobY == KNOB - 1) tiles.shadow else tiles.glint
            onKnobRing -> tiles.outline
            checked -> palette.accent.base
            else -> tiles.lip
        }
    }
}
