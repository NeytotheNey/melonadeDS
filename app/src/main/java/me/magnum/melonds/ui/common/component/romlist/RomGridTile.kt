package me.magnum.melonds.ui.common.component.romlist

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.pixel.FOCUS_MARGIN
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.PixelTileButton
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.currentPixelCellPx
import me.magnum.melonds.ui.common.pixel.pixelTileCells
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.RomTileStyle
import me.magnum.melonds.ui.romlist.romFileStem
import me.magnum.melonds.ui.romlist.romTileStyle
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

// Sizes in cells
private const val TILE_PADDING = 2
private const val TILE_FRAME = 2 * (FOCUS_MARGIN + 1 + TILE_PADDING)
private const val ART_GAP = 2
private const val BADGE_INSET = 1
private const val SHORT_SCREEN_ART_HEIGHT = 42

/** Portrait DS cases are a little taller than wide. */
private const val BOX_ART_ASPECT_RATIO = 0.9f

/** How the grid's tiles are laid out, the same for all of them; heights are in cells. */
@Immutable
data class RomGridTileLayout(val artHeight: Int, val showsWholeArt: Boolean, val titleLines: Int, val height: Int)

/** The layout for tiles [width] wide; on a short screen the art gets a low box and the title one line, so that two rows fit. */
@Composable
fun rememberRomGridTileLayout(width: Dp, isShortScreen: Boolean): RomGridTileLayout {
    val typography = PixelTheme.typography
    val cell = currentPixelCellPx()
    val widthCells = with(LocalDensity.current) { width.roundToPx() } / cell
    val artHeight = if (isShortScreen) SHORT_SCREEN_ART_HEIGHT else ((widthCells - TILE_FRAME) / BOX_ART_ASPECT_RATIO).toInt()
    val titleLines = if (isShortScreen) 1 else 2
    val textLines = Array(titleLines) { typography.body } + typography.small
    return RomGridTileLayout(artHeight, isShortScreen, titleLines, pixelTileCells(0, *textLines) + artHeight + ART_GAP + 2 * TILE_PADDING)
}

/** A grid tile with art or banner icon, title, publisher and year; tap opens the details, long press opens settings. */
@Composable
fun RomGridTile(
    modifier: Modifier,
    rom: Rom,
    tileLayout: RomGridTileLayout,
    onClick: () -> Unit,
    onLongClick: () -> Unit,
    retrieveTitleIcon: suspend () -> RomIcon,
    metadata: RomLibraryMetadata,
) {
    val romIcon by rememberRomIcon(rom, retrieveTitleIcon)
    val tileImage = rememberTileImage(metadata, metadata.tileImage)
    val style = romTileStyle(rom.config.customName, rom.name, rom.fileName, metadata, hasArt = tileImage.image != null)
    val focus = rememberPixelFocus()

    PixelTileButton(
        onClick = onClick,
        modifier = modifier
            .fillMaxWidth()
            .height(cellsDp(tileLayout.height))
            .reportsRomFocus(rom)
            .focusRequester(rememberReturningFocusRequester(rom))
            .then(focus.modifier),
        colors = PixelTheme.palette.tiles,
        focused = focus.showsRing,
        alpha = 1f,
        contentAlignment = Alignment.TopStart,
        onLongClick = onLongClick,
        onLongClickLabel = stringResource(R.string.rom_tile_settings),
    ) {
        Column(Modifier.padding(cellsDp(TILE_PADDING))) {
            Box(Modifier.padding(bottom = cellsDp(ART_GAP)).fillMaxWidth().height(cellsDp(tileLayout.artHeight))) {
                RomTileArt(
                    modifier = Modifier.fillMaxSize(),
                    romIcon = romIcon,
                    image = tileImage.image,
                    onImageFailed = tileImage.onFailed,
                    contentScale = if (tileLayout.showsWholeArt) ContentScale.Fit else ContentScale.Crop,
                )
                if (tileImage.image != null) {
                    BannerIconBadge(Modifier.align(Alignment.BottomStart).padding(cellsDp(BADGE_INSET)), romIcon)
                }
                if (metadata.hasAchievements) {
                    AchievementsBadge(Modifier.align(Alignment.TopEnd).padding(cellsDp(BADGE_INSET)))
                }
            }
            PixelText(
                text = if (style == RomTileStyle.NO_METADATA) romFileStem(rom.fileName) else metadata.displayTitle(rom),
                maxLines = tileLayout.titleLines,
                minLines = tileLayout.titleLines,
            )
            RomMetaLine(style, metadata)
        }
    }
}

@Composable
private fun RomMetaLine(style: RomTileStyle, metadata: RomLibraryMetadata) {
    val textStyle = PixelTheme.typography.small
    if (style == RomTileStyle.NO_METADATA) {
        PixelText(stringResource(R.string.rom_tile_no_metadata), style = textStyle, maxLines = 1)
        return
    }
    Row(horizontalArrangement = Arrangement.spacedBy(cellsDp(ART_GAP))) {
        metadata.publisher?.let { PixelText(it, Modifier.weight(1f, fill = false), style = textStyle, maxLines = 1) }
        metadata.releaseYear?.let { PixelText(it.toString(), style = textStyle, maxLines = 1) }
    }
}

@MelonPreviewSet
@Composable
private fun PreviewRomGridTile() {
    PixelTheme {
        Row(Modifier.background(PixelTheme.palette.background).padding(8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf(PreviewRomLibrary.roms[0], PreviewRomLibrary.roms[5], PreviewRomLibrary.roms[7]).forEach { rom ->
                RomGridTile(
                    modifier = Modifier.width(112.dp),
                    rom = rom,
                    tileLayout = rememberRomGridTileLayout(112.dp, isShortScreen = false),
                    onClick = { },
                    onLongClick = { },
                    retrieveTitleIcon = { PreviewRomLibrary.icon },
                    metadata = PreviewRomLibrary.metadataFor(rom),
                )
            }
        }
    }
}
