package me.magnum.melonds.ui.common.pixel

import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

// Sizes in cells of a flat list row: the space before the icon, the icon column and the gap between icon and text
internal const val FLAT_ROW_PADDING = 5
internal const val FLAT_ICON_SIZE = 20
internal const val FLAT_ROW_GAP = 7

/** The title line of flat rows and slots, in plain sans-serif text unlike the pixel font around them. */
internal val FlatTitleStyle = TextStyle(fontFamily = FontFamily.Default, fontWeight = FontWeight.Medium, fontSize = 15.sp, lineHeight = 20.sp)

/** The detail line under a flat title. */
internal val FlatDetailStyle = FlatTitleStyle.copy(fontWeight = FontWeight.Normal)

/** The accent [band] that fills a flat item while it has the focus or is pressed, and the divider [line] at the bottom of the other rows, made once per palette. */
internal class FlatRowBackgrounds(palette: PixelPalette, cache: PixelTileCache) {
    val band = Modifier.pixelFocusBand(palette.accent, cache)
    val line = evenMix(palette.background, palette.muted).let { color -> Modifier.drawBehind { drawDivider(color) } }
}

@Composable
internal fun rememberFlatRowBackgrounds(): FlatRowBackgrounds {
    val palette = PixelTheme.palette
    val cache = LocalPixelTileCache.current
    return remember(palette, cache) { FlatRowBackgrounds(palette, cache) }
}

/** The line between rows: one cell tall at the bottom edge, from the left edge of the title to the right edge of the row. */
private fun DrawScope.drawDivider(color: Color) {
    val cell = pixelCellPx()
    val start = ((FLAT_ROW_PADDING + FLAT_ICON_SIZE + FLAT_ROW_GAP) * cell).toFloat()
    drawRect(color, Offset(start, size.height - cell), Size(size.width - start, cell.toFloat()))
}

/** The even mix of [a] and [b] in RGB. */
private fun evenMix(a: Color, b: Color) = Color((a.red + b.red) / 2, (a.green + b.green) / 2, (a.blue + b.blue) / 2)
