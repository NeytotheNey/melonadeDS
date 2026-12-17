package me.magnum.melonds.ui.common.component.romlist

import androidx.annotation.StringRes
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.pixel.LocalPixelInk
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelFocus
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.FLAT_ICON_SIZE
import me.magnum.melonds.ui.common.pixel.FLAT_ROW_GAP
import me.magnum.melonds.ui.common.pixel.FLAT_ROW_PADDING
import me.magnum.melonds.ui.common.pixel.FlatDetailStyle
import me.magnum.melonds.ui.common.pixel.FlatTitleStyle
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.rememberFlatRowBackgrounds
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.pixel.toInk
import me.magnum.melonds.ui.common.pixel.touchTargetCells
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.relativeAge

// Sizes in cells
private const val ROW_HEIGHT = 28

/** A flat row of the library list and the button for the ROM's settings; tap opens the details, long press or confirm hold the settings. Focus or a press fills it with an accent band; other rows have a divider line at the bottom. */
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
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val palette = PixelTheme.palette
    val banded = focus.showsRing || pressed
    val settingsFocus = rememberPixelFocus()
    val settingsInteraction = remember { MutableInteractionSource() }
    val settingsPressed by settingsInteraction.collectIsPressedAsState()
    val settingsBanded = settingsFocus.showsRing || settingsPressed
    val backgrounds = rememberFlatRowBackgrounds()
    val colors = if (banded) palette.accent else palette.tiles
    val ink = Color(colors.ink)
    val detailColor = if (banded) ink else palette.muted

    Row(
        modifier
            .reportsRomFocus(rom)
            .height(IntrinsicSize.Min)
            // No line while the settings button has its band, or it shows through the band's cut corners
            .then(
                when {
                    banded -> backgrounds.band
                    settingsBanded -> Modifier
                    else -> backgrounds.line
                },
            ),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Row(
            Modifier
                .weight(1f)
                .heightIn(min = cellsDp(ROW_HEIGHT))
                .focusRequester(mainFocusRequester)
                .focusProperties { end = settingsFocusRequester }
                .then(focus.modifier)
                .combinedClickable(
                    interactionSource = interactionSource,
                    indication = null,
                    role = Role.Button,
                    onLongClickLabel = stringResource(R.string.rom_tile_settings),
                    onLongClick = onConfigClick,
                    onClick = onClick,
                )
                .padding(start = cellsDp(FLAT_ROW_PADDING)),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(cellsDp(FLAT_ROW_GAP)),
        ) {
            CompositionLocalProvider(LocalPixelInk provides colors.toInk()) {
                RomIconImage(romIcon, Modifier.size(cellsDp(FLAT_ICON_SIZE)))
            }
            Column(Modifier.weight(1f)) {
                BasicText(title, style = FlatTitleStyle.copy(color = ink), maxLines = 1, overflow = TextOverflow.Ellipsis)
                BasicText("${lastPlayedText(rom)} · ${rom.fileName}", style = FlatDetailStyle.copy(color = detailColor), maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
            BasicText(stringResource(rom.systemLabel()), style = FlatDetailStyle.copy(color = detailColor), maxLines = 1)
        }
        FlatSettingsButton(
            onClick = onConfigClick,
            rowInk = ink,
            banded = settingsBanded,
            focus = settingsFocus,
            interactionSource = settingsInteraction,
            modifier = Modifier
                .width(cellsDp(touchTargetCells()))
                .fillMaxHeight()
                .focusRequester(settingsFocusRequester)
                .focusProperties { start = mainFocusRequester },
        )
    }
}

/** The button for a ROM's settings as a bare icon in the row's [rowInk], with its own accent band while [banded]: focused or pressed, as the row tracks through [focus] and [interactionSource]. */
@Composable
private fun FlatSettingsButton(
    onClick: () -> Unit,
    rowInk: Color,
    banded: Boolean,
    focus: PixelFocus,
    interactionSource: MutableInteractionSource,
    modifier: Modifier,
) {
    val palette = PixelTheme.palette
    val band = rememberFlatRowBackgrounds().band
    val description = stringResource(R.string.rom_settings)
    Box(
        modifier
            .then(focus.modifier)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .semantics { contentDescription = description }
            .then(if (banded) band else Modifier),
        contentAlignment = Alignment.Center,
    ) {
        val color = if (banded) Color(palette.accent.ink) else rowInk
        PixelIconImage(PixelIcons.GAME_SETTINGS, ink = PixelInk(color, null))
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
