package me.magnum.melonds.ui.common.component.romlist

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.State
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import coil.compose.AsyncImage
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.ui.common.pixel.LocalPixelInk
import me.magnum.melonds.ui.common.pixel.LocalPixelTileCache
import me.magnum.melonds.ui.common.pixel.PixelBadge
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.romlist.RelativeAge
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

// Sizes in cells
private const val ICON_BADGE_SIZE = 18
private const val ART_PADDING = 2

/** The button for a ROM's settings. */
@Composable
internal fun RomSettingsButton(onClick: () -> Unit, modifier: Modifier) {
    val focus = rememberPixelFocus()
    val description = stringResource(R.string.rom_settings)
    PixelButton(onClick, modifier.then(focus.modifier).semantics { contentDescription = description }, focused = focus.showsRing) {
        PixelIconImage(PixelIcons.GAME_SETTINGS)
    }
}

/** The art on the details: the tile's picture or banner icon, with nothing drawn over it. */
@Composable
fun RomArtThumbnail(
    modifier: Modifier,
    rom: Rom,
    retrieveTitleIcon: suspend () -> RomIcon,
    metadata: RomLibraryMetadata,
) {
    val romIcon by rememberRomIcon(rom, retrieveTitleIcon)
    val tileImage = rememberTileImage(metadata, metadata.tileImage)
    RomTileArt(modifier, romIcon, tileImage.image, tileImage.onFailed)
}

@Composable
fun relativeAgeText(age: RelativeAge): String {
    return when (age) {
        RelativeAge.JustNow -> stringResource(R.string.relative_just_now)
        is RelativeAge.Hours -> stringResource(R.string.relative_hours_ago, age.hours)
        RelativeAge.Yesterday -> stringResource(R.string.relative_yesterday)
        is RelativeAge.Days -> pluralStringResource(R.plurals.relative_days_ago, age.days, age.days)
        RelativeAge.LastWeek -> stringResource(R.string.relative_last_week)
        is RelativeAge.Weeks -> pluralStringResource(R.plurals.relative_weeks_ago, age.weeks, age.weeks)
        RelativeAge.LastMonth -> stringResource(R.string.relative_last_month)
        is RelativeAge.Months -> pluralStringResource(R.plurals.relative_months_ago, age.months, age.months)
        RelativeAge.LastYear -> stringResource(R.string.relative_last_year)
        is RelativeAge.Years -> pluralStringResource(R.plurals.relative_years_ago, age.years, age.years)
    }
}

internal class TileImage(val image: Any?, val onFailed: () -> Unit)

/** The [image] to try for a tile; it becomes null after a failed load so the tile shows the banner icon. */
@Composable
internal fun rememberTileImage(metadata: RomLibraryMetadata, image: Any?): TileImage {
    var failedImage by remember(metadata.artModifiedAt) { mutableStateOf<Any?>(null) }
    return TileImage(image.takeIf { it != failedImage }) { failedImage = image }
}

/** The picture on a tile: the downloaded art, cropped or whole by [contentScale], else the banner icon. */
@Composable
internal fun RomTileArt(
    modifier: Modifier,
    romIcon: RomIcon?,
    image: Any?,
    onImageFailed: () -> Unit,
    contentScale: ContentScale = ContentScale.Crop,
) {
    when {
        image != null && LocalInspectionMode.current -> {
            // Previews can't load files, so a game's art is a color of its own
            val hue = (image.hashCode() and 0xFF) / 255f * 360f
            Box(modifier.background(Brush.linearGradient(listOf(Color.hsl(hue, 0.6f, 0.45f), Color.hsl((hue + 35f) % 360f, 0.7f, 0.22f)))))
        }
        image != null -> {
            AsyncImage(
                modifier = modifier,
                model = image,
                contentDescription = null,
                contentScale = contentScale,
                onError = { onImageFailed() },
            )
        }
        else -> RomIconImage(romIcon, modifier.padding(cellsDp(ART_PADDING)))
    }
}

/** The banner icon on a small plate, in the corner of a tile whose picture is something else. */
@Composable
internal fun BannerIconBadge(modifier: Modifier, romIcon: RomIcon?) {
    val tiles = PixelTheme.palette.tiles
    RomIconImage(
        romIcon = romIcon,
        modifier = modifier.size(cellsDp(ICON_BADGE_SIZE)).background(Color(tiles.base)).border(cellsDp(1), Color(tiles.outline)).padding(cellsDp(1)),
    )
}

@Composable
internal fun AchievementsBadge(modifier: Modifier) {
    val description = stringResource(R.string.rom_tile_has_achievements)
    PixelBadge(TrophyGlyphs, PixelTheme.palette.accent, modifier.semantics { contentDescription = description })
}

private val TrophyGlyphs = listOf(PixelIcons.TROPHY)

/** The ROM's banner icon in its own sharp pixels, or a cartridge if it has none; nothing is drawn while it loads. */
@Composable
internal fun RomIconImage(romIcon: RomIcon?, modifier: Modifier) {
    val ink = LocalPixelInk.current.color
    val cache = LocalPixelTileCache.current
    val picture = remember(romIcon, ink, cache) { romIcon?.let { it.bitmap?.asImageBitmap() ?: cache.icon(PixelIcons.CARTRIDGE, PixelInk(ink, null), 1) } }
    Spacer(
        modifier.drawBehind {
            if (picture == null) return@drawBehind
            val box = IntSize(size.width.toInt(), size.height.toInt())
            val fitted = wholePixelFit(box, IntSize(picture.width, picture.height))
            drawImage(
                image = picture,
                dstOffset = IntOffset((box.width - fitted.width) / 2, (box.height - fitted.height) / 2),
                dstSize = fitted,
                filterQuality = FilterQuality.None,
            )
        },
    )
}

/** The size at which a [picture] fits a [box] with each of its pixels a whole number of device pixels, or just fits if the box is too small for that. */
internal fun wholePixelFit(box: IntSize, picture: IntSize): IntSize {
    if (picture.width <= 0 || picture.height <= 0) return IntSize.Zero
    val scale = minOf(box.width / picture.width, box.height / picture.height)
    if (scale >= 1) return IntSize(picture.width * scale, picture.height * scale)
    val shrink = minOf(box.width.toFloat() / picture.width, box.height.toFloat() / picture.height)
    return IntSize((picture.width * shrink).toInt(), (picture.height * shrink).toInt())
}

@Composable
internal fun rememberRomIcon(rom: Rom, retrieveTitleIcon: suspend () -> RomIcon): State<RomIcon?> {
    // Effects don't run in a preview
    val initialIcon = if (LocalInspectionMode.current) PreviewRomLibrary.icon else null
    return produceState(initialValue = initialIcon, key1 = rom.uri) {
        value = retrieveTitleIcon()
    }
}
