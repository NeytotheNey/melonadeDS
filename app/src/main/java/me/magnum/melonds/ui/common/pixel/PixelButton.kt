package me.magnum.melonds.ui.common.pixel

import androidx.compose.foundation.combinedClickable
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
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.semantics.Role
import me.magnum.melonds.ui.common.view.PixelColors

private const val DISABLED_ALPHA = 0.5f

/** A raised 16-bit button in [colors], faded when not [enabled]; its bounds take in a one-cell margin for the [focused] ring, the outline and the lip. */
@Composable
fun PixelButton(
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    colors: PixelColors = PixelTheme.palette.tiles,
    focused: Boolean = false,
    enabled: Boolean = true,
    contentAlignment: Alignment = Alignment.Center,
    content: @Composable BoxScope.() -> Unit,
) {
    PixelTileButton(onClick, modifier, colors, focused, if (enabled) 1f else DISABLED_ALPHA, contentAlignment, enabled, content = content)
}

/** [PixelButton] with the tile and its content drawn at [alpha], the focus ring staying solid. */
@Composable
internal fun PixelTileButton(
    onClick: () -> Unit,
    modifier: Modifier,
    colors: PixelColors,
    focused: Boolean,
    alpha: Float,
    contentAlignment: Alignment,
    enabled: Boolean = true,
    onLongClick: (() -> Unit)? = null,
    onLongClickLabel: String? = null,
    content: @Composable BoxScope.() -> Unit,
) {
    val interactionSource = remember { MutableInteractionSource() }
    val pressed = interactionSource.collectIsPressedAsState()
    val focusColor = PixelTheme.palette.focus
    val cache = LocalPixelTileCache.current
    val ring = remember(focused, focusColor, cache) { Modifier.pixelFocusOutline(focused, focusColor, cache) }
    val fade = if (alpha < 1f) Modifier.alpha(alpha) else Modifier
    val tile = remember(colors, pressed, cache) { Modifier.pixelTile(colors, cache) { pressed.value }.pixelTileInset { pressed.value } }
    Box(
        modifier
            .then(ring)
            .then(fade)
            .combinedClickable(interactionSource, indication = null, enabled = enabled, role = Role.Button, onLongClickLabel = onLongClickLabel, onLongClick = onLongClick, onClick = onClick)
            .then(tile),
        contentAlignment = rememberCellAlignment(contentAlignment),
    ) {
        CompositionLocalProvider(LocalPixelInk provides colors.toInk()) {
            content()
        }
    }
}

/** A tab label: an accent tile when [selected], plain muted text otherwise, in the same place either way, ringed while [focused]. */
@Composable
fun PixelTab(text: String, selected: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier, focused: Boolean = false) {
    val palette = PixelTheme.palette
    val cache = LocalPixelTileCache.current
    val ring = remember(focused, palette.focus, cache) { Modifier.pixelFocusOutline(focused, palette.focus, cache) }
    val interactionSource = remember { MutableInteractionSource() }
    val pressed = interactionSource.collectIsPressedAsState()
    val tile = remember(selected, palette.accent, pressed, cache) {
        val inset = Modifier.pixelTileInset { selected && pressed.value }
        if (selected) Modifier.pixelTile(palette.accent, cache) { pressed.value }.then(inset) else inset
    }
    Box(
        modifier
            .then(ring)
            .selectable(selected, interactionSource, indication = null, role = Role.Tab, onClick = onClick)
            .then(tile),
        contentAlignment = rememberCellAlignment(Alignment.Center),
    ) {
        val ink = if (selected) palette.accent.toInk() else PixelInk(palette.muted, null)
        PixelText(text, ink = ink, maxLines = 1)
    }
}
