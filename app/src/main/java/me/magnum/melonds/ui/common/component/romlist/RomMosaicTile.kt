package me.magnum.melonds.ui.common.component.romlist

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.PixelTileButton
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.pixelTileCells
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.romlist.MosaicTileSize
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.RomTileStyle
import me.magnum.melonds.ui.romlist.relativeAge
import me.magnum.melonds.ui.romlist.romFileStem
import me.magnum.melonds.ui.romlist.romTileStyle
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

// Sizes in cells
private const val CAPTION_PADDING = 2
private const val BADGE_INSET = 1
private const val BUTTON_HEIGHT = 20
private const val BUTTON_PADDING = 3

/** The label on a featured mosaic tile; only the first one offers to play right away. */
enum class MosaicEyebrow {
    CONTINUE,
    RECENT,
}

/** A mosaic cell: the picture above a caption; featured tiles add a label, the time, a settings button and, on the first one, Play. */
@Composable
fun RomMosaicTile(
    modifier: Modifier,
    rom: Rom,
    size: MosaicTileSize,
    eyebrow: MosaicEyebrow?,
    upFocusRequester: FocusRequester? = null,
    isLastInRow: Boolean = false,
    onClick: () -> Unit,
    onPlayClick: () -> Unit,
    onSettingsClick: () -> Unit,
    retrieveTitleIcon: suspend () -> RomIcon,
    metadata: RomLibraryMetadata,
) {
    val isFeatured = size == MosaicTileSize.FEATURED
    val romIcon by rememberRomIcon(rom, retrieveTitleIcon)
    val tileImage = rememberTileImage(metadata, if (size == MosaicTileSize.WIDE) metadata.titleArtFile ?: metadata.tileImage else metadata.tileImage)
    val style = romTileStyle(rom.config.customName, rom.name, rom.fileName, metadata, hasArt = tileImage.image != null)
    val title = if (style == RomTileStyle.NO_METADATA) romFileStem(rom.fileName) else metadata.displayTitle(rom)
    val tileFocusRequester = rememberReturningFocusRequester(rom)
    val firstButtonFocusRequester = remember { FocusRequester() }
    val focus = rememberPixelFocus()

    PixelTileButton(
        onClick = onClick,
        modifier = modifier
            .reportsRomFocus(rom)
            .focusRequester(tileFocusRequester)
            .focusProperties {
                if (isFeatured) {
                    down = firstButtonFocusRequester
                }
                upFocusRequester?.let { up = it }
                if (isLastInRow) {
                    end = FocusRequester.Cancel
                }
            }
            .then(focus.modifier),
        colors = PixelTheme.palette.tiles,
        focused = focus.showsRing,
        alpha = 1f,
        contentAlignment = Alignment.TopStart,
        onLongClick = onSettingsClick,
        onLongClickLabel = stringResource(R.string.rom_tile_settings),
    ) {
        Column(Modifier.fillMaxSize()) {
            Box(Modifier.weight(1f).fillMaxWidth()) {
                RomTileArt(Modifier.fillMaxSize(), romIcon, tileImage.image, tileImage.onFailed)
                eyebrow?.let { MosaicEyebrowLabel(Modifier.align(Alignment.TopStart).padding(cellsDp(BADGE_INSET)), it) }
                if (metadata.hasAchievements) {
                    AchievementsBadge(Modifier.align(Alignment.TopEnd).padding(cellsDp(BADGE_INSET)))
                }
            }
            if (isFeatured) {
                FeaturedCaption(rom, title, onPlayClick.takeIf { eyebrow == MosaicEyebrow.CONTINUE }, onSettingsClick, tileFocusRequester, firstButtonFocusRequester)
            } else {
                PixelText(title, Modifier.fillMaxWidth().padding(horizontal = cellsDp(CAPTION_PADDING)), style = PixelTheme.typography.small, maxLines = 1, textAlign = TextAlign.Center)
            }
        }
    }
}

/** The featured tile's title, time and buttons; the settings button moves up beside the text where there is no Play. */
@Composable
private fun FeaturedCaption(
    rom: Rom,
    title: String,
    onPlayClick: (() -> Unit)?,
    onSettingsClick: () -> Unit,
    tileFocusRequester: FocusRequester,
    firstButtonFocusRequester: FocusRequester,
) {
    val lastPlayedAge = rom.lastPlayed?.let { relativeAgeText(relativeAge(it.time, System.currentTimeMillis())) }
    val buttonHeight = cellsDp(pixelTileCells(BUTTON_HEIGHT, PixelTheme.typography.body))
    val text = @Composable { modifier: Modifier ->
        Column(modifier) {
            PixelText(title, maxLines = 1)
            lastPlayedAge?.let { PixelText(it, style = PixelTheme.typography.small, maxLines = 1) }
        }
    }
    Column(Modifier.padding(cellsDp(CAPTION_PADDING))) {
        if (onPlayClick != null) {
            text(Modifier)
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            if (onPlayClick != null) {
                MosaicPlayButton(onPlayClick, Modifier.weight(1f).height(buttonHeight).focusRequester(firstButtonFocusRequester).focusProperties { up = tileFocusRequester })
            } else {
                text(Modifier.weight(1f))
            }
            RomSettingsButton(
                onClick = onSettingsClick,
                modifier = Modifier
                    .size(buttonHeight)
                    .then(if (onPlayClick == null) Modifier.focusRequester(firstButtonFocusRequester) else Modifier)
                    .focusProperties {
                        up = tileFocusRequester
                        if (onPlayClick == null) {
                            left = tileFocusRequester
                        }
                    },
            )
        }
    }
}

@Composable
private fun MosaicPlayButton(onClick: () -> Unit, modifier: Modifier) {
    val focus = rememberPixelFocus()
    PixelButton(onClick, modifier.then(focus.modifier), colors = PixelButtonColors.A, focused = focus.showsRing) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(BUTTON_PADDING))) {
            PixelIconImage(PixelIcons.PLAY)
            PixelText(stringResource(R.string.play), maxLines = 1)
        }
    }
}

@Composable
private fun MosaicEyebrowLabel(modifier: Modifier, eyebrow: MosaicEyebrow) {
    val accent = PixelTheme.palette.accent
    val text = when (eyebrow) {
        MosaicEyebrow.CONTINUE -> R.string.rom_tile_continue
        MosaicEyebrow.RECENT -> R.string.rom_tile_recent
    }
    PixelText(
        text = stringResource(text).uppercase(),
        modifier = modifier.background(Color(accent.base)).border(cellsDp(1), Color(accent.outline)).padding(horizontal = cellsDp(CAPTION_PADDING + 1), vertical = cellsDp(1)),
        style = PixelTheme.typography.small,
        ink = PixelInk(Color(accent.ink), null),
        maxLines = 1,
    )
}

@MelonPreviewSet
@Composable
private fun PreviewRomMosaicTiles() {
    PixelTheme {
        Row(Modifier.background(PixelTheme.palette.background).padding(8.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            listOf(
                Triple(PreviewRomLibrary.roms[0], MosaicTileSize.FEATURED, DpSize(187.dp, 182.dp)),
                Triple(PreviewRomLibrary.roms[7], MosaicTileSize.SINGLE, DpSize(90.dp, 88.dp)),
            ).forEach { (rom, size, dimensions) ->
                RomMosaicTile(
                    modifier = Modifier.size(dimensions),
                    rom = rom,
                    size = size,
                    eyebrow = MosaicEyebrow.CONTINUE.takeIf { size == MosaicTileSize.FEATURED },
                    onClick = { },
                    onPlayClick = { },
                    onSettingsClick = { },
                    retrieveTitleIcon = { PreviewRomLibrary.icon },
                    metadata = PreviewRomLibrary.metadataFor(rom),
                )
            }
        }
    }
}
