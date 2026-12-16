package me.magnum.melonds.ui.common.component.romlist

import androidx.annotation.StringRes
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.res.stringResource
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.PixelTileButton
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.pixelTileCells
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.pixel.touchTargetCells
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.relativeAge

// Sizes in cells
private const val ROW_HEIGHT = 30
private const val ICON_SIZE = 18
private const val ROW_PADDING = 3
private const val ROW_GAP = 4

/** A row of the library list and the button for the ROM's settings; tap opens the details, long press or confirm hold the settings. */
@Composable
fun RomListTile(
    modifier: Modifier,
    rom: Rom,
    title: String,
    onClick: () -> Unit,
    onConfigClick: () -> Unit,
    retrieveTitleIcon: suspend () -> RomIcon,
) {
    val romIcon by rememberRomIcon(rom, retrieveTitleIcon)
    val mainFocusRequester = rememberReturningFocusRequester(rom)
    val settingsFocusRequester = remember { FocusRequester() }
    val focus = rememberPixelFocus()
    val typography = PixelTheme.typography

    Row(modifier.reportsRomFocus(rom).height(cellsDp(pixelTileCells(ROW_HEIGHT, typography.body, typography.small)))) {
        PixelTileButton(
            onClick = onClick,
            modifier = Modifier
                .weight(1f)
                .fillMaxHeight()
                .focusRequester(mainFocusRequester)
                .focusProperties { end = settingsFocusRequester }
                .then(focus.modifier),
            colors = PixelTheme.palette.tiles,
            focused = focus.showsRing,
            alpha = 1f,
            contentAlignment = Alignment.CenterStart,
            onLongClick = onConfigClick,
            onLongClickLabel = stringResource(R.string.rom_tile_settings),
        ) {
            Row(
                Modifier.padding(horizontal = cellsDp(ROW_PADDING)),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP)),
            ) {
                RomIconImage(romIcon, Modifier.size(cellsDp(ICON_SIZE)))
                Column(Modifier.weight(1f)) {
                    PixelText(title, maxLines = 1)
                    PixelText("${lastPlayedText(rom)} · ${rom.fileName}", style = typography.small, maxLines = 1)
                }
                PixelText(stringResource(rom.systemLabel()), style = typography.small, maxLines = 1)
            }
        }
        RomSettingsButton(
            onClick = onConfigClick,
            modifier = Modifier
                .width(cellsDp(touchTargetCells()))
                .fillMaxHeight()
                .focusRequester(settingsFocusRequester)
                .focusProperties { start = mainFocusRequester },
        )
    }
}

@Composable
private fun lastPlayedText(rom: Rom): String {
    val lastPlayed = rom.lastPlayed ?: return stringResource(R.string.rom_list_never_played)
    val age = relativeAgeText(relativeAge(lastPlayed.time, System.currentTimeMillis()))
    return stringResource(R.string.rom_list_played, age.replaceFirstChar { it.lowercase() })
}

@StringRes
private fun Rom.systemLabel(): Int = when {
    isDsiWareTitle -> R.string.rom_system_dsiware
    system == RomSystem.GBA -> R.string.rom_system_gba
    else -> R.string.rom_system_ds
}
