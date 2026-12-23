package me.magnum.melonds.ui.common.preference

import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.selection.toggleable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.Dp
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.ToggleBox
import me.magnum.melonds.ui.common.terminal.toggleLook

/** A row that is a switch, with an ON or OFF box at its end. */
@Composable
fun SwitchItem(
    name: String,
    isOn: Boolean,
    onToggle: (Boolean) -> Unit,
    modifier: Modifier = Modifier,
    horizontalPadding: Dp = SETTING_ROW_PADDING,
    caption: String? = null,
    captionMaxLines: Int = Int.MAX_VALUE,
    enabled: Boolean = true,
) {
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focus.showsRing || pressed
    val press = focus.modifier.toggleable(isOn, interactionSource, indication = null, enabled = enabled, role = Role.Switch, onValueChange = onToggle)
    SettingRow(name, caption, active, modifier.then(press), enabled, horizontalPadding, captionMaxLines) {
        val look = toggleLook(isOn, onFill = active && !TerminalTheme.colors.dark, pressed = false)
        ToggleBox(isOn, look, focused = false, if (enabled) Modifier else Modifier.alpha(DISABLED_CONTROL_ALPHA))
    }
}

private const val DISABLED_CONTROL_ALPHA = 0.4f
