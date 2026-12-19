package me.magnum.melonds.ui.common.pixel

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.sp
import me.magnum.melonds.ui.common.view.PixelIcon

// Sizes in cells of a flat list row: the space before the icon, the icon column and the gap between icon and text
internal const val FLAT_ROW_PADDING = 5
internal const val FLAT_ICON_SIZE = 20
internal const val FLAT_ROW_GAP = 7

/** The title line of flat rows and slots, in plain sans-serif text unlike the pixel font around them. */
internal val FlatTitleStyle = TextStyle(fontFamily = FontFamily.Default, fontWeight = FontWeight.Medium, fontSize = 15.sp, lineHeight = 20.sp)

/** The detail line under a flat title. */
internal val FlatDetailStyle = FlatTitleStyle.copy(fontWeight = FontWeight.Normal)

/**
 * The accent [band] that fills a flat item while it has the focus or is pressed, and the divider [line] at the bottom of the other rows,
 * made once per palette; [lineWithoutIcon] is the line of a row whose text starts where the icon would.
 */
internal class FlatRowBackgrounds(palette: PixelPalette, cache: PixelTileCache) {
    val band = Modifier.pixelFocusBand(palette.accent, cache)
    val line = palette.dividerColor.let { color -> Modifier.drawBehind { drawDivider(color, FLAT_ROW_PADDING + FLAT_ICON_SIZE + FLAT_ROW_GAP) } }
    val lineWithoutIcon = palette.dividerColor.let { color -> Modifier.drawBehind { drawDivider(color, FLAT_ROW_PADDING) } }
}

@Composable
internal fun rememberFlatRowBackgrounds(): FlatRowBackgrounds {
    val palette = PixelTheme.palette
    val cache = LocalPixelTileCache.current
    return remember(palette, cache) { FlatRowBackgrounds(palette, cache) }
}

/**
 * A flat menu item as in the library list: [icon], if any, a title and an optional [summary], and [trailing] at the end, given the color of the summary.
 * Focus or a press fills it with the accent band, else a line runs along its bottom when it has a [divider].
 * The caller tracks the focus and puts what reports it in [modifier], before the clickable.
 */
@Composable
internal fun FlatMenuRow(
    icon: PixelIcon?,
    title: String,
    summary: String?,
    focused: Boolean,
    onClick: () -> Unit,
    modifier: Modifier,
    danger: Boolean = false,
    divider: Boolean = true,
    trailing: (@Composable (detailColor: Color) -> Unit)? = null,
) {
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val banded = focused || pressed
    val palette = PixelTheme.palette
    val colors = if (banded) palette.accent else palette.tiles
    val ink = Color(colors.ink)
    val detailColor = if (banded) ink else palette.muted
    val backgrounds = rememberFlatRowBackgrounds()
    val background = when {
        banded -> backgrounds.band
        !divider -> Modifier
        icon != null -> backgrounds.line
        else -> backgrounds.lineWithoutIcon
    }
    Row(
        modifier
            .fillMaxWidth()
            .then(background)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .padding(horizontal = cellsDp(FLAT_ROW_PADDING)),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(cellsDp(FLAT_ROW_GAP)),
    ) {
        // Icons in the trailing part take the ink of the band or of the background
        CompositionLocalProvider(LocalPixelInk provides colors.toInk()) {
            if (icon != null) {
                val iconInk = if (danger && !banded) PixelInk(palette.danger, Color(colors.inkShadow)) else colors.toInk()
                Box(Modifier.width(cellsDp(FLAT_ICON_SIZE)), contentAlignment = Alignment.Center) {
                    PixelIconImage(icon, ink = iconInk)
                }
            }
            Column(Modifier.weight(1f)) {
                BasicText(title, style = FlatTitleStyle.copy(color = ink), maxLines = 1, overflow = TextOverflow.Ellipsis)
                summary?.let { BasicText(it, style = FlatDetailStyle.copy(color = detailColor), maxLines = 1, overflow = TextOverflow.Ellipsis) }
            }
            trailing?.invoke(detailColor)
        }
    }
}

/** The line between rows: one cell tall at the bottom edge, from the start edge of the title, [startCells] in, to the end edge of the row, mirrored in right-to-left layouts. */
private fun DrawScope.drawDivider(color: Color, startCells: Int) {
    val cell = pixelCellPx()
    val start = (startCells * cell).toFloat()
    val width = size.width - start
    if (width <= 0f) return
    val left = if (layoutDirection == LayoutDirection.Rtl) 0f else start
    drawRect(color, Offset(left, size.height - cell), Size(width, cell.toFloat()))
}

/** The color of the line between flat rows. */
internal val PixelPalette.dividerColor: Color get() = evenMix(background, muted)

/** The even mix of [a] and [b] in RGB. */
private fun evenMix(a: Color, b: Color) = Color((a.red + b.red) / 2, (a.green + b.green) / 2, (a.blue + b.blue) / 2)
