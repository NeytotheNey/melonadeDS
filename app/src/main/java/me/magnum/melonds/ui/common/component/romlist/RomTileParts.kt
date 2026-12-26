package me.magnum.melonds.ui.common.component.romlist

import androidx.annotation.StringRes
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import coil.compose.AsyncImage
import coil.request.CachePolicy
import coil.request.ImageRequest
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.terminal.terminalFrameOver
import me.magnum.melonds.ui.romlist.RelativeAge
import me.magnum.melonds.ui.romlist.relativeAge

/** The picture on the details: the downloaded art, cropped, else [emblem]; a cover has a border in [frameColor], and a game icon none. Without [downloadsCovers], the player's answer now, an icon only comes from the cache. */
@Composable
internal fun RomArtThumbnail(metadata: RomLibraryMetadata, downloadsCovers: Boolean, frameColor: Color, modifier: Modifier, emblem: @Composable (Modifier) -> Unit) {
    // Art written again to the same path is an equal model, which AsyncImage alone would not load again; an icon that wasn't cached is tried again once it may be downloaded
    key(metadata.artModifiedAt, downloadsCovers) {
        val image = metadata.tileImage
        var failedImage by remember { mutableStateOf<Any?>(null) }
        var loadedImage by remember { mutableStateOf<Any?>(null) }
        val frame = if (metadata.cover != null) Modifier.terminalFrameOver(frameColor) else Modifier
        when {
            image == null || image == failedImage -> emblem(modifier)
            LocalInspectionMode.current -> {
                // Previews can't load files, so a game's art is a color of its own
                Box(modifier.then(frame).background(previewArtBrush(image)))
            }
            else -> AsyncImage(
                modifier = if (loadedImage == image) modifier.then(frame) else modifier,
                model = ImageRequest.Builder(LocalContext.current)
                    .data(image)
                    .networkCachePolicy(if (downloadsCovers) CachePolicy.ENABLED else CachePolicy.DISABLED)
                    .build(),
                contentDescription = null,
                contentScale = ContentScale.Crop,
                onSuccess = { loadedImage = image },
                onError = { failedImage = image },
            )
        }
    }
}

/** What stands for the art [image] in a preview. */
internal fun previewArtBrush(image: Any): Brush {
    val hue = (image.hashCode() and 0xFF) / 255f * 360f
    return Brush.linearGradient(listOf(Color.hsl(hue, 0.6f, 0.45f), Color.hsl((hue + 35f) % 360f, 0.7f, 0.22f)))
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

/** How long ago [rom] was played, or that it never was. */
@Composable
internal fun lastPlayedText(rom: Rom): String {
    val lastPlayed = rom.lastPlayed ?: return stringResource(R.string.rom_filter_not_played)
    return relativeAgeText(relativeAge(lastPlayed.time, System.currentTimeMillis()))
}

/** The short name of the ROM's system. */
@StringRes
internal fun Rom.systemLabel(): Int = when {
    isDsiWareTitle -> R.string.rom_system_dsiware
    system == RomSystem.GBA -> R.string.rom_system_gba
    else -> R.string.rom_system_ds
}
