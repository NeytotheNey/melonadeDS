package me.magnum.melonds.ui.common

import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.RomIconFiltering
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.romlist.RomIcon

/** A ROM of a plain list to pick one from. */
@Composable
fun PickerRomRow(rom: Rom, onClick: () -> Unit, retrieveIcon: suspend (Rom) -> RomIcon, modifier: Modifier = Modifier) {
    val icon by produceState<RomIcon?>(null, rom.hashCode()) { value = retrieveIcon(rom) }
    TerminalPageRow(
        title = rom.config.customName ?: rom.name,
        onClick = onClick,
        modifier = modifier,
        summary = rom.fileName,
        end = if (rom.isDsiWareTitle) TerminalRowEnd.Value(stringResource(R.string.rom_system_dsiware), TerminalTheme.colors.dsTag) else TerminalRowEnd.None,
        leading = { PageRowIcon(icon) },
    )
}

/** A game's own icon at the start of a [TerminalPageRow]. */
@Composable
internal fun PageRowIcon(icon: RomIcon?) {
    Image(
        bitmap = icon?.bitmap?.asImageBitmap() ?: ImageBitmap(1, 1),
        contentDescription = null,
        modifier = Modifier.size(48.dp),
        filterQuality = if (icon?.filtering == RomIconFiltering.NONE) FilterQuality.None else DrawScope.DefaultFilterQuality,
    )
}
