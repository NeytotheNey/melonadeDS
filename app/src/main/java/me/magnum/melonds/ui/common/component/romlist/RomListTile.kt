package me.magnum.melonds.ui.common.component.romlist

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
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
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import coil.size.Scale
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.GameCover
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalDashedDivider
import me.magnum.melonds.ui.romlist.ui.preview.LibraryPreviewTheme
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

private val ART_SIZE = 56.dp
private val CREST_SIZE = 52.dp
private val BAR = 3.dp
private val ROW_GAP = 16.dp
private val ROW_HEIGHT = 76.dp
private val SETTINGS_WIDTH = 48.dp

/** A row of the library list with the ROM's settings button; a tap is for the caller to select or start the game, long press or a held confirm opens the settings. */
@Composable
internal fun RomListTile(rom: Rom, title: String, cover: GameCover?, isSelected: Boolean, art: GameArtSource, onClick: () -> Unit, onConfigClick: () -> Unit, modifier: Modifier = Modifier) {
    val colors = TerminalTheme.colors
    val mainFocusRequester = rememberReturningFocusRequester(rom)
    val settingsFocusRequester = remember { FocusRequester() }
    Row(
        modifier
            .reportsRomFocus(rom)
            .height(IntrinsicSize.Min)
            .then(if (isSelected) Modifier.background(colors.rowFill) else Modifier),
    ) {
        val interactionSource = remember { MutableInteractionSource() }
        val pressed by interactionSource.collectIsPressedAsState()
        val active = isSelected || pressed
        Row(
            Modifier
                .weight(1f)
                .then(if (active) Modifier.selectedRow(colors.rowFill, colors.rowBar) else Modifier)
                .terminalDashedDivider(colors.line, BAR + ROW_GAP + ART_SIZE + ROW_GAP)
                .focusRequester(mainFocusRequester)
                .focusProperties { end = settingsFocusRequester }
                .combinedClickable(
                    interactionSource = interactionSource,
                    indication = null,
                    onClickLabel = stringResource(if (isSelected) R.string.play else R.string.pixel_hint_select),
                    role = Role.Button,
                    onLongClickLabel = stringResource(R.string.rom_tile_settings),
                    onLongClick = onConfigClick,
                    onClick = onClick,
                )
                .semantics { selected = isSelected }
                .heightIn(min = ROW_HEIGHT)
                .padding(start = BAR + ROW_GAP, top = 8.dp, end = 12.dp, bottom = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(ROW_GAP),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            RowArt(rom, title, cover, art)
            RowTexts(rom, title, active, Modifier.weight(1f))
            // Only the light theme fills the row with the accent, where no other color stays readable
            val tag = if (active && !colors.dark) colors.ink else if (rom.system == RomSystem.GBA) colors.gbaTag else colors.dsTag
            TerminalText(stringResource(rom.systemLabel()), style = TerminalTheme.typography.mono13, color = tag, maxLines = 1)
        }
        SettingsButton(
            onClick = onConfigClick,
            isRowSelected = isSelected,
            modifier = Modifier
                .width(SETTINGS_WIDTH)
                .fillMaxHeight()
                .terminalDashedDivider(colors.line)
                .reportsRomButtonFocus(rom)
                .focusRequester(settingsFocusRequester)
                .focusProperties { start = mainFocusRequester },
        )
    }
}

/** The title, which a narrow list gives a second line, over when the game was played and its file. */
@Composable
private fun RowTexts(rom: Rom, title: String, active: Boolean, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    Column(modifier, verticalArrangement = Arrangement.spacedBy(4.dp)) {
        TerminalText(title.terminalCaps(), style = typography.mono16.spaced(), color = if (active) colors.rowTitle else colors.ink, maxLines = 2)
        TerminalText("${lastPlayedText(rom).terminalCaps()} · ${rom.fileName}", style = typography.mono13, color = if (active) colors.rowDetail else colors.dim, maxLines = 1)
    }
}

/** The fill of the selected row, with a bar at its start. */
private fun Modifier.selectedRow(fill: Color, bar: Color): Modifier = drawBehind {
    drawRect(fill)
    val width = linePx(BAR)
    drawRect(bar, Offset(if (layoutDirection == LayoutDirection.Rtl) size.width - width else 0f, 0f), Size(width, size.height))
}

@Composable
private fun RowArt(rom: Rom, title: String, cover: GameCover?, art: GameArtSource) {
    val colors = TerminalTheme.colors
    val tint = rememberTint(rom, art, if (colors.dark) colors.dim else colors.ground)
    val ink = if (colors.dark) tint.value else colors.ink
    val picture = rememberCover(cover, DpSize(ART_SIZE, ART_SIZE), Scale.FILL)
    if (picture != null) {
        FramedCover(picture, ink, borderWidth = 1.dp, Modifier.size(ART_SIZE))
        return
    }
    Box(Modifier.size(ART_SIZE).drawBehind { if (!colors.dark) drawRect(tint.value) }, contentAlignment = Alignment.Center) {
        GameEmblem(rom, title, art, ink, Modifier.size(CREST_SIZE))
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

/** Three sliders with lines [lineWidth] thick, which is meant for a picture nine times as large. */
internal fun DrawScope.drawSliders(color: Color, lineWidth: Dp = 2.dp) {
    val line = linePx(lineWidth)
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
                RomListTile(rom, rom.name, cover = PreviewRomLibrary.metadataFor(rom).cover.takeIf { index == 0 }, isSelected = index == 1, GameArtSource.Preview, onClick = {}, onConfigClick = {})
            }
        }
    }
}
