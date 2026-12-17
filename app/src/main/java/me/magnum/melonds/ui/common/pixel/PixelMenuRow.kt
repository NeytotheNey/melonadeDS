package me.magnum.melonds.ui.common.pixel

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelIcons

// Sizes in cells; a tile's height takes in its focus margin, outline and lip, 8 cells in all
private const val ROW_HEIGHT = 32
private const val ROW_HEIGHT_NO_SUMMARY = 28
private const val ROW_PADDING = 6

/** A full-width row with an icon, a title and a one-line summary, and an arrow unless something else goes on the right. */
@Composable
fun PixelMenuRow(
    icon: PixelIcon?,
    title: String,
    summary: String?,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    focused: Boolean = false,
    danger: Boolean = false,
    trailing: @Composable () -> Unit = { PixelIconImage(PixelIcons.ARROW_RIGHT) },
) {
    val typography = PixelTheme.typography
    val dangerColor = if (danger) PixelTheme.palette.danger else null
    val height = if (summary != null) pixelTileCells(ROW_HEIGHT, typography.label, typography.small) else pixelTileCells(ROW_HEIGHT_NO_SUMMARY, typography.label)
    PixelButton(
        onClick = onClick,
        modifier = modifier.fillMaxWidth().height(cellsDp(height)),
        focused = focused,
        contentAlignment = Alignment.CenterStart,
    ) {
        Row(Modifier.fillMaxWidth().padding(horizontal = cellsDp(ROW_PADDING)), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(ROW_PADDING))) {
            val ink = LocalPixelInk.current
            if (icon != null) {
                PixelIconImage(icon, ink = dangerColor?.let { PixelInk(it, ink.shadow) } ?: ink)
            }
            Column(Modifier.weight(1f)) {
                PixelText(title, style = typography.label, maxLines = 1)
                summary?.let { PixelText(it, style = typography.small, maxLines = 1) }
            }
            trailing()
        }
    }
}
