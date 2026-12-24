package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.DropdownMenu
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.RectangleShape
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.pixel.rememberKeyFocusRequester
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus

/** One line of a [TerminalMenu]. */
class TerminalMenuItem(val text: String, val enabled: Boolean = true, val onClick: () -> Unit)

/** A menu in a 1px box over the place it is called from, whose first line takes the focus of keys; Material only places the window. */
@Composable
fun TerminalMenu(expanded: Boolean, onDismissRequest: () -> Unit, items: List<TerminalMenuItem>, modifier: Modifier = Modifier) {
    val colors = TerminalTheme.colors
    DropdownMenu(
        expanded = expanded,
        onDismissRequest = onDismissRequest,
        modifier = modifier,
        shape = RectangleShape,
        containerColor = colors.ground,
        tonalElevation = 0.dp,
        shadowElevation = 0.dp,
        border = BorderStroke(1.dp, colors.segmentLine),
    ) {
        val first = items.indexOfFirst { it.enabled }
        items.forEachIndexed { index, item ->
            // Asked for only together with its line, as nothing can take the focus when every line is disabled
            MenuLine(item, if (index == first) Modifier.focusRequester(rememberKeyFocusRequester()) else Modifier)
        }
    }
}

@Composable
private fun MenuLine(item: TerminalMenuItem, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focus.showsRing || pressed
    Box(
        modifier
            .then(focus.modifier)
            .fillMaxWidth()
            .then(if (active) Modifier.focusedRow(colors) else Modifier)
            .clickable(interactionSource, indication = null, enabled = item.enabled, role = Role.Button, onClick = item.onClick)
            .fadedUnless(item.enabled)
            .heightIn(min = 48.dp)
            .padding(start = 19.dp, top = 8.dp, end = 24.dp, bottom = 8.dp),
        contentAlignment = Alignment.CenterStart,
    ) {
        TerminalText(item.text.terminalCaps(), style = TerminalTheme.typography.mono14.spaced(), color = if (active) colors.rowTitle else colors.ink)
    }
}
