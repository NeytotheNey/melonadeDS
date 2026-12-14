package me.magnum.melonds.ui.common.pixel

import android.graphics.Color as AndroidColor
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.view.PixelMask

private const val FADED_ALPHA = 0.4f
private const val DASH = 2

/** A save slot: its [screenshot], [name] and [date] on a tile, or a dashed outline when [date] is null because the slot is empty; [compact] shrinks the screenshot, [onLongClick] is for saved slots. */
@Composable
fun PixelSlotCard(
    name: String,
    date: String?,
    screenshot: ImageBitmap?,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    focused: Boolean = false,
    faded: Boolean = false,
    compact: Boolean = false,
    onLongClick: (() -> Unit)? = null,
) {
    val alpha = if (faded) FADED_ALPHA else 1f
    if (date == null) {
        EmptySlotCard(name, onClick, modifier, focused, alpha, compact)
        return
    }
    PixelTileButton(onClick, modifier, PixelTheme.palette.tiles, focused, alpha, Alignment.CenterStart, onLongClick = onLongClick) {
        SlotCardRow(compact, Modifier) {
            SlotScreenshot(screenshot, compact)
            Column {
                PixelText(name, maxLines = 1)
                PixelText(date, style = PixelTheme.typography.small, maxLines = 1)
            }
        }
    }
}

// The layout saved and empty cards share, so a card's text stays put whichever its slot turns out to be
@Composable
private fun SlotCardRow(compact: Boolean, modifier: Modifier, content: @Composable () -> Unit) {
    Row(
        modifier.padding(horizontal = cellsDp(if (compact) 2 else 3)),
        horizontalArrangement = Arrangement.spacedBy(cellsDp(if (compact) 3 else 5)),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        content()
    }
}

@Composable
private fun screenshotSize(compact: Boolean) = DpSize(cellsDp(if (compact) 16 else 32), cellsDp(if (compact) 12 else 24))

// The screenshot sunk into the face, with the ink shadow along its top and left edges
@Composable
private fun SlotScreenshot(screenshot: ImageBitmap?, compact: Boolean) {
    val empty = Color(PixelTheme.palette.tiles.lip)
    val edge = LocalPixelInk.current.shadow ?: empty
    Box(
        Modifier
            .size(screenshotSize(compact))
            .drawBehind {
                if (screenshot != null) {
                    // Fits the picture at its own shape, since a GBA screenshot is 3:2 and the box is the DS screen's 4:3
                    val scale = minOf(size.width / screenshot.width, size.height / screenshot.height)
                    val fitted = IntSize((screenshot.width * scale).toInt(), (screenshot.height * scale).toInt())
                    drawRect(empty)
                    drawImage(screenshot, dstOffset = IntOffset((size.width.toInt() - fitted.width) / 2, (size.height.toInt() - fitted.height) / 2), dstSize = fitted)
                } else {
                    drawRect(empty)
                }
                val cell = minOf(pixelCellPx().toFloat(), size.width, size.height)
                drawRect(edge, size = Size(size.width, cell))
                drawRect(edge, topLeft = Offset(0f, cell), size = Size(cell, size.height - cell))
            },
    )
}

// Empty slots have no tile: a dashed outline where the tile's would be, solid in the focus color and unfaded while focused, text where a saved card has it
@Composable
private fun EmptySlotCard(name: String, onClick: () -> Unit, modifier: Modifier, focused: Boolean, alpha: Float, compact: Boolean) {
    val palette = PixelTheme.palette
    val outlineColor = if (focused) palette.focus else Color(palette.tiles.base).copy(alpha = alpha)
    val outline = remember(focused, outlineColor) { Modifier.emptySlotOutline(focused, outlineColor) }
    val inset = remember { Modifier.pixelTileInset { false } }
    val interactionSource = remember { MutableInteractionSource() }
    Box(
        modifier
            .then(outline)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .then(inset),
        contentAlignment = rememberCellAlignment(Alignment.CenterStart),
    ) {
        val ink = PixelInk(palette.muted, null)
        SlotCardRow(compact, if (alpha < 1f) Modifier.alpha(alpha) else Modifier) {
            Spacer(Modifier.size(screenshotSize(compact)))
            Column {
                PixelText(name, ink = ink, maxLines = 1)
                PixelText(stringResource(R.string.pixel_slot_empty), style = PixelTheme.typography.small, ink = ink, maxLines = 1)
            }
        }
    }
}

private fun Modifier.emptySlotOutline(solid: Boolean, color: Color): Modifier = drawWithCache {
    val grid = pixelGrid(size)
    if (!grid.fitsTile) return@drawWithCache onDrawBehind {}
    val face = PixelMask(grid.columns, grid.rows)
    face.addNotchedRect(FOCUS_MARGIN, FOCUS_MARGIN, grid.tileColumns, grid.tileRows - LIP)
    val inside = face.interior()
    val argb = color.toArgb()
    val ring = cellBitmap(grid.columns, grid.rows) { x, y ->
        val isDash = solid || ((x + y) / DASH) % 2 == 0
        if (face[x, y] && !inside[x, y] && isDash) argb else AndroidColor.TRANSPARENT
    }
    onDrawBehind { drawCells(ring, grid) }
}
