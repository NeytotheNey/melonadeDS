package me.magnum.melonds.ui.common.component.romlist

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalFlatRow
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalDashedDivider
import me.magnum.melonds.ui.romlist.ui.preview.LibraryPreviewTheme
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

private val ART_SIZE = 56.dp
private val CREST_SIZE = 52.dp
// The row's bar, its art and the gaps around it
private val DIVIDER_START = 91.dp
private val SETTINGS_WIDTH = 48.dp

/** A row of the library list with the ROM's settings button; a tap is for the caller to select or start the game, long press or a held confirm opens the settings. */
@Composable
internal fun RomListTile(rom: Rom, title: String, isSelected: Boolean, art: GameArtSource, onClick: () -> Unit, onConfigClick: () -> Unit, modifier: Modifier = Modifier) {
    val colors = TerminalTheme.colors
    val mainFocusRequester = rememberReturningFocusRequester(rom)
    val settingsFocusRequester = remember { FocusRequester() }
    Row(
        modifier
            .reportsRomFocus(rom)
            .height(IntrinsicSize.Min)
            .then(if (isSelected) Modifier.background(colors.rowFill) else Modifier)
            .terminalDashedDivider(colors.line, DIVIDER_START),
    ) {
        TerminalFlatRow(
            title = title,
            onClick = onClick,
            modifier = Modifier
                .weight(1f)
                .focusRequester(mainFocusRequester)
                .focusProperties { end = settingsFocusRequester }
                .semantics { selected = isSelected },
            summary = "${lastPlayedText(rom).terminalCaps()} · ${rom.fileName}",
            end = TerminalRowEnd.Value(stringResource(rom.systemLabel()), if (rom.system == RomSystem.GBA) colors.gbaTag else colors.dsTag),
            focused = isSelected,
            divider = false,
            leadingWidth = ART_SIZE,
            leading = { RowArt(rom, title, art) },
            onLongClickLabel = stringResource(R.string.rom_tile_settings),
            onLongClick = onConfigClick,
        )
        SettingsButton(
            onClick = onConfigClick,
            isRowSelected = isSelected,
            modifier = Modifier
                .width(SETTINGS_WIDTH)
                .fillMaxHeight()
                .focusRequester(settingsFocusRequester)
                .focusProperties { start = mainFocusRequester },
        )
    }
}

@Composable
private fun RowArt(rom: Rom, title: String, art: GameArtSource) {
    val colors = TerminalTheme.colors
    val tint = rememberTint(rom, art, if (colors.dark) colors.dim else colors.ground)
    Box(Modifier.size(ART_SIZE).drawBehind { if (!colors.dark) drawRect(tint.value) }, contentAlignment = Alignment.Center) {
        GameEmblem(rom, title, art, if (colors.dark) tint.value else colors.ink, Modifier.size(CREST_SIZE))
    }
}

/** The button for a ROM's settings: a small picture of sliders, with a frame while it has the focus. */
@Composable
private fun SettingsButton(onClick: () -> Unit, isRowSelected: Boolean, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val description = stringResource(R.string.rom_settings)
    val focused = focus.showsRing
    val ink = if (focused || pressed || isRowSelected) colors.ink else colors.dim
    Box(
        modifier
            .then(focus.modifier)
            .terminalBox(if (pressed) colors.pressed else Color.Transparent)
            .then(if (focused) Modifier.terminalBox(border = colors.ink, borderWidth = 2.dp, borderInset = 4.dp) else Modifier)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        Spacer(Modifier.size(18.dp).drawBehind { drawSliders(ink) })
    }
}

// How far along each of the three lines its knob sits
private val KNOBS = floatArrayOf(0.65f, 0.2f, 0.5f)

private fun DrawScope.drawSliders(color: Color) {
    val line = linePx(2.dp)
    val knob = 3 * line
    KNOBS.forEachIndexed { index, place ->
        val middle = (size.height * (2 * index + 1) / (2 * KNOBS.size)).toInt().toFloat()
        drawRect(color, Offset(0f, middle), Size(size.width, line))
        drawRect(color, Offset((size.width * place).toInt().toFloat(), middle - line), Size(line * 2, knob))
    }
}

@MelonPreviewSet
@Composable
private fun PreviewRomListTile() {
    LibraryPreviewTheme {
        Column(Modifier.background(TerminalTheme.colors.ground)) {
            PreviewRomLibrary.roms.take(3).forEachIndexed { index, rom ->
                RomListTile(rom, rom.name, isSelected = index == 1, GameArtSource.Preview, onClick = {}, onConfigClick = {})
            }
        }
    }
}
