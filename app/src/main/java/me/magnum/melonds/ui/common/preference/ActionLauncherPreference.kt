package me.magnum.melonds.ui.common.preference

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus

/** A row showing a setting's [value] that launches [onLaunchAction], with an arrow after [trailingContent]; a row that launches nothing only tells the value. */
@Composable
fun ActionLauncherItem(
    name: String,
    value: String?,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    onLaunchAction: (() -> Unit)?,
    horizontalPadding: Dp = SETTING_ROW_PADDING,
    valueMaxLines: Int = 1,
    trailingContent: (@Composable () -> Unit)? = null,
) {
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focus.showsRing || pressed
    val press = if (onLaunchAction != null) {
        focus.modifier.clickable(interactionSource, indication = null, enabled = enabled, role = Role.Button, onClick = onLaunchAction)
    } else {
        Modifier
    }
    SettingRow(name, value, active, modifier.then(press), enabled, horizontalPadding, valueMaxLines) {
        Row(horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
            trailingContent?.invoke()
            if (onLaunchAction != null) SettingRowArrow(active)
        }
    }
}
