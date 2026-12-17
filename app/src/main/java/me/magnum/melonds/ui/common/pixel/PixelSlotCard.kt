package me.magnum.melonds.ui.common.pixel

import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.view.PixelColors

private const val FADED_ALPHA = 0.4f
private const val EMPTY_FRAME_ALPHA = 0.6f

// Sizes in cells
private const val SLOT_PADDING = 3
private const val SLOT_GAP = 4

/** A flat save slot: its [screenshot], [name] and [date], or an empty frame and "Empty" when [date] is null because the slot is empty; the accent band fills it while [focused] or pressed. [compact] shrinks the picture, [faded] dims the content, [onLongClick] is for saved slots. */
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
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val palette = PixelTheme.palette
    val banded = focused || pressed
    val band = rememberFlatRowBackgrounds().band
    val ink = if (banded) Color(palette.accent.ink) else Color(palette.tiles.ink)
    val detailColor = if (banded) ink else palette.muted
    val pictureSize = DpSize(cellsDp(if (compact) 16 else 32), cellsDp(if (compact) 12 else 24))
    Row(
        modifier
            .then(if (banded) band else Modifier)
            .combinedClickable(interactionSource, indication = null, role = Role.Button, onLongClick = onLongClick.takeIf { date != null }, onClick = onClick)
            .then(if (faded) Modifier.alpha(FADED_ALPHA) else Modifier)
            .padding(cellsDp(SLOT_PADDING)),
        horizontalArrangement = Arrangement.spacedBy(cellsDp(SLOT_GAP)),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (date != null) {
            SlotScreenshot(screenshot, palette.tiles, Modifier.size(pictureSize))
        } else {
            EmptyFrame(detailColor, Modifier.size(pictureSize))
        }
        Column {
            BasicText(name, style = FlatTitleStyle.copy(color = ink), maxLines = 1, overflow = TextOverflow.Ellipsis)
            BasicText(date ?: stringResource(R.string.pixel_slot_empty), style = FlatDetailStyle.copy(color = detailColor), maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
    }
}

// The screenshot fitted at its own shape, since a GBA screenshot is 3:2 and the box is the DS screen's 4:3, on the tiles' lip color
@Composable
private fun SlotScreenshot(screenshot: ImageBitmap?, tiles: PixelColors, modifier: Modifier) {
    val empty = Color(tiles.lip)
    Box(
        modifier.drawBehind {
            drawRect(empty)
            if (screenshot != null) {
                val scale = minOf(size.width / screenshot.width, size.height / screenshot.height)
                val fitted = IntSize((screenshot.width * scale).toInt(), (screenshot.height * scale).toInt())
                drawImage(screenshot, dstOffset = IntOffset((size.width.toInt() - fitted.width) / 2, (size.height.toInt() - fitted.height) / 2), dstSize = fitted)
            }
        },
    )
}

// An empty slot's picture: a faded one-cell outline in [color] where the screenshot would be
@Composable
private fun EmptyFrame(color: Color, modifier: Modifier) {
    val frame = color.copy(alpha = color.alpha * EMPTY_FRAME_ALPHA)
    Box(
        modifier.drawBehind {
            val cell = minOf(pixelCellPx().toFloat(), size.width / 2, size.height / 2)
            drawRect(frame, size = Size(size.width, cell))
            drawRect(frame, topLeft = Offset(0f, size.height - cell), size = Size(size.width, cell))
            drawRect(frame, topLeft = Offset(0f, cell), size = Size(cell, size.height - 2 * cell))
            drawRect(frame, topLeft = Offset(size.width - cell, cell), size = Size(cell, size.height - 2 * cell))
        },
    )
}
