package me.magnum.melonds.ui.common.pixel

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.selection.selectable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.semantics.Role
import me.magnum.melonds.ui.common.view.PixelColors

/** A raised 16-bit button in [colors], its bounds taking in the outline and lip; [focused] shows the controller focus ring. */
@Composable
fun PixelButton(
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    colors: PixelColors = PixelTheme.palette.tiles,
    focused: Boolean = false,
    contentAlignment: Alignment = Alignment.Center,
    content: @Composable BoxScope.() -> Unit,
) {
    val interactionSource = remember { MutableInteractionSource() }
    val pressed = interactionSource.collectIsPressedAsState()
    Box(
        modifier
            .pixelFocusOutline(focused, PixelTheme.palette.focus)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .pixelTile(colors) { pressed.value }
            .pixelTileInset { pressed.value },
        contentAlignment = contentAlignment,
    ) {
        CompositionLocalProvider(LocalPixelInk provides colors.toInk()) {
            content()
        }
    }
}

/** A tab label: an accent tile when [selected], plain muted text otherwise, in the same place either way. */
@Composable
fun PixelTab(text: String, selected: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val palette = PixelTheme.palette
    val interactionSource = remember { MutableInteractionSource() }
    val pressed = interactionSource.collectIsPressedAsState()
    val tabModifier = modifier.selectable(selected, interactionSource, indication = null, role = Role.Tab, onClick = onClick)
    val tile = if (selected) tabModifier.pixelTile(palette.accent) { pressed.value } else tabModifier
    Box(tile.pixelTileInset { selected && pressed.value }, contentAlignment = Alignment.Center) {
        val ink = if (selected) palette.accent.toInk() else PixelInk(palette.muted, null)
        PixelText(text, ink = ink, maxLines = 1)
    }
}
