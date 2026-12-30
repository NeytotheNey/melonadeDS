package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R

private const val DS_SCREEN_ASPECT = 4f / 3f
private const val RESTING_PICTURE_ALPHA = 0.75f

/** A save slot: its [picture] over [name] and [date], or a flat box and "Empty" while [date] is null; a new [printKey] prints the picture in, [fillHeight] stretches it to the height given, and a null [onClick] makes it a still picture. */
@Composable
fun TerminalSlotCard(
    name: String,
    date: String?,
    picture: ImageBitmap?,
    onClick: (() -> Unit)?,
    modifier: Modifier = Modifier,
    selected: Boolean = false,
    enabled: Boolean = true,
    fillHeight: Boolean = false,
    printKey: Any? = null,
    onLongClickLabel: String? = null,
    onLongClick: (() -> Unit)? = null,
) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = selected || pressed
    val edge = if (active) colors.rowBar else colors.line
    Column(
        modifier
            .terminalBox(border = edge, borderWidth = if (active) 2.dp else 1.dp)
            .then(
                if (onClick == null) Modifier else Modifier
                    .combinedClickable(
                        interactionSource,
                        indication = null,
                        enabled = enabled,
                        role = Role.Button,
                        onLongClickLabel = onLongClickLabel,
                        onLongClick = onLongClick.takeIf { date != null },
                        onClick = onClick,
                    )
                    .semantics { this.selected = selected }
            )
            .fadedUnless(enabled)
            .padding(5.dp),
        verticalArrangement = Arrangement.spacedBy(5.dp),
    ) {
        val pictureSize = if (fillHeight) Modifier.fillMaxWidth().weight(1f) else Modifier.fillMaxWidth().aspectRatio(DS_SCREEN_ASPECT)
        val dimmed = if (colors.dark && !active && onClick != null) Modifier.alpha(RESTING_PICTURE_ALPHA) else Modifier
        val print = Modifier.terminalReveal(TerminalReveal.PRINT, printKey)
        Spacer(pictureSize.terminalBox(colors.pictureEmpty).then(dimmed).then(print).slotPicture(picture))
        val ink = if (active) colors.onAccent else colors.text
        val style = TerminalTheme.typography.mono12
        FlowRow(
            Modifier.fillMaxWidth().terminalBox(if (active) colors.accent else Color.Transparent).padding(horizontal = 5.dp, vertical = 3.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            TerminalText(name.terminalCaps(), Modifier.padding(end = 6.dp), style, ink, maxLines = 1)
            TerminalText((date ?: stringResource(R.string.pixel_slot_empty)).terminalCaps(), style = style, color = ink, maxLines = 1)
        }
    }
}

// The whole picture at its own shape, since a GBA picture is 3:2 and the box is not
private fun Modifier.slotPicture(picture: ImageBitmap?): Modifier = if (picture == null) this else drawBehind {
    val scale = minOf(size.width / picture.width, size.height / picture.height)
    val fitted = IntSize((picture.width * scale).toInt(), (picture.height * scale).toInt())
    if (fitted.width > 0 && fitted.height > 0) {
        drawImage(picture, dstOffset = IntOffset((size.width.toInt() - fitted.width) / 2, (size.height.toInt() - fitted.height) / 2), dstSize = fitted)
    }
}
