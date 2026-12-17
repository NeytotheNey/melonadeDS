package me.magnum.melonds.ui.common.component.romlist

import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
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
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.pixel.CARTRIDGE_SLOT_ROWS
import me.magnum.melonds.ui.common.pixel.CartridgeShape
import me.magnum.melonds.ui.common.pixel.FlatTitleStyle
import me.magnum.melonds.ui.common.pixel.LocalPixelInk
import me.magnum.melonds.ui.common.pixel.LocalPixelTileCache
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cartridgeScale
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.view.PixelColors
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.RomTileStyle
import me.magnum.melonds.ui.romlist.romFileStem
import me.magnum.melonds.ui.romlist.romTileStyle
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

// The gap between a cartridge and the game's name, in cells
private const val NAME_GAP = 2

/**
 * A game of the grid as a pixel-art cartridge with its art on the label and its name under it; tap opens the details, long press opens settings.
 * DS games and DSiWare get the DS card, GBA games the GBA cartridge, [scale] device pixels per cell, at the bottom of a slot as tall as the tallest
 * cartridge so a row lines up. Controller focus or a press draws the cartridge in the accent colors; focus also draws the name in the focus color.
 */
@Composable
fun RomGridTile(
    modifier: Modifier,
    rom: Rom,
    scale: Int,
    onClick: () -> Unit,
    onLongClick: () -> Unit,
    retrieveTitleIcon: suspend () -> RomIcon,
    metadata: RomLibraryMetadata,
) {
    val romIcon by rememberRomIcon(rom, retrieveTitleIcon)
    val tileImage = rememberTileImage(metadata, metadata.tileImage)
    val style = romTileStyle(rom.config.customName, rom.name, rom.fileName, metadata, hasArt = tileImage.image != null)
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val palette = PixelTheme.palette
    val focused = focus.showsRing
    val colors = if (focused || pressed) palette.accent else palette.tiles
    val shape = if (rom.system == RomSystem.GBA) CartridgeShape.GBA else CartridgeShape.DS

    Column(
        modifier
            .fillMaxWidth()
            .reportsRomFocus(rom)
            .focusRequester(rememberReturningFocusRequester(rom))
            .then(focus.modifier)
            .combinedClickable(
                interactionSource = interactionSource,
                indication = null,
                role = Role.Button,
                onLongClickLabel = stringResource(R.string.rom_tile_settings),
                onLongClick = onLongClick,
                onClick = onClick,
            ),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(cellsDp(NAME_GAP)),
    ) {
        val slotHeight = with(LocalDensity.current) { (CARTRIDGE_SLOT_ROWS * scale).toDp() }
        Box(Modifier.fillMaxWidth().height(slotHeight), contentAlignment = Alignment.BottomCenter) {
            Cartridge(shape, colors, scale) {
                if (tileImage.image != null) {
                    RomTileArt(Modifier.fillMaxSize(), romIcon, tileImage.image, tileImage.onFailed, ContentScale.Crop)
                } else {
                    // The ink contrasts with the base, not with the outline-colored plate; every ramp's glint does, its brightest end
                    CompositionLocalProvider(LocalPixelInk provides PixelInk(Color(colors.glint), null)) {
                        RomIconImage(romIcon, Modifier.fillMaxSize())
                    }
                }
            }
        }
        BasicText(
            text = if (style == RomTileStyle.NO_METADATA) romFileStem(rom.fileName) else metadata.displayTitle(rom),
            modifier = Modifier.fillMaxWidth(),
            style = FlatTitleStyle.copy(color = if (focused) palette.focus else Color(palette.tiles.ink), textAlign = TextAlign.Center),
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
    }
}

/** [shape] in [colors] at [scale] device pixels per cell, with [label] filling the inside of its label on a plate in the outline color. */
@Composable
private fun Cartridge(shape: CartridgeShape, colors: PixelColors, scale: Int, label: @Composable () -> Unit) {
    val cache = LocalPixelTileCache.current
    val bitmap = remember(shape, colors, cache) { cache.cartridge(shape, colors) }
    val size = IntSize(shape.columns * scale, shape.rows * scale)
    val density = LocalDensity.current
    Box(
        Modifier
            .size(with(density) { size.width.toDp() }, with(density) { size.height.toDp() })
            .drawBehind { drawImage(bitmap, dstSize = size, filterQuality = FilterQuality.None) },
    ) {
        // The label's outline is part of the bitmap; the art goes inside it
        Box(
            Modifier
                .offset { IntOffset((shape.labelLeft + 1) * scale, (shape.labelTop + 1) * scale) }
                .size(with(density) { ((shape.labelColumns - 2) * scale).toDp() }, with(density) { ((shape.labelRows - 2) * scale).toDp() })
                .background(Color(colors.outline)),
        ) {
            label()
        }
    }
}

@MelonPreviewSet
@Composable
private fun PreviewRomGridTile() {
    PixelTheme {
        Row(Modifier.background(PixelTheme.palette.background).padding(8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.Bottom) {
            val scale = with(LocalDensity.current) { cartridgeScale(140.dp.roundToPx()) }
            listOf(PreviewRomLibrary.roms[0], PreviewRomLibrary.roms[5], PreviewRomLibrary.roms[7]).forEach { rom ->
                RomGridTile(
                    modifier = Modifier.width(140.dp),
                    rom = rom,
                    scale = scale,
                    onClick = { },
                    onLongClick = { },
                    retrieveTitleIcon = { PreviewRomLibrary.icon },
                    metadata = PreviewRomLibrary.metadataFor(rom),
                )
            }
        }
    }
}
