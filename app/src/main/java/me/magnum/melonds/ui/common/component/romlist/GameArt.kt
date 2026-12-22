package me.magnum.melonds.ui.common.component.romlist

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Spacer
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.State
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.ui.common.crest.Crest
import me.magnum.melonds.ui.common.crest.CrestPattern
import me.magnum.melonds.ui.common.crest.crestSeed
import me.magnum.melonds.ui.common.crest.gameTint
import me.magnum.melonds.ui.common.crest.rememberGameTint
import me.magnum.melonds.ui.common.terminal.TerminalBigText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.romlist.titleInitials
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

/** Where the library gets a game's icon and tint: from memory, which a composition may ask, else by loading them. */
@Stable
class GameArtSource(
    val cachedIcon: (Rom) -> RomIcon?,
    val loadIcon: suspend (Rom) -> RomIcon,
    val cachedTint: (Rom) -> Int?,
    val loadTint: suspend (Rom) -> Int,
) {
    companion object {
        /** For previews: the one icon there is, and the tint a game without a colored icon gets. */
        val Preview = GameArtSource({ PreviewRomLibrary.icon }, { PreviewRomLibrary.icon }, { gameTint(null, crestSeed(it)) }, { gameTint(null, crestSeed(it)) })
    }
}

private const val TINT_FADE_MS = 120

/** The tint of [rom], or [placeholder] until it is known; without effects it comes with no fade. */
@Composable
internal fun rememberTint(rom: Rom, art: GameArtSource, placeholder: Color): State<Color> {
    val fadeMillis = if (rememberTerminalMotion().wipes) TINT_FADE_MS else 0
    return rememberGameTint(rom, art.cachedTint, art.loadTint, placeholder, fadeMillis)
}

/** What stands for a game in [color]: its crest, or without crests its own icon, or its title's first letters when it has none. */
@Composable
internal fun GameEmblem(rom: Rom, title: String, art: GameArtSource, color: Color, modifier: Modifier) {
    if (TerminalTheme.style.crests) {
        val seed = crestSeed(rom)
        Crest(remember(seed) { CrestPattern.of(seed) }, color, modifier)
        return
    }
    val icon by rememberRomIcon(rom, art)
    val bitmap = icon?.bitmap
    when {
        bitmap != null -> PixelPicture(remember(bitmap) { bitmap.asImageBitmap() }, modifier)
        // Nothing while it loads, so no letters show for a moment before an icon
        icon != null -> GameLetters(title, color, modifier)
        else -> Spacer(modifier)
    }
}

private const val LETTERS_SHARE = 0.9f

@Composable
private fun GameLetters(title: String, color: Color, modifier: Modifier) {
    Box(modifier, contentAlignment = Alignment.Center) {
        BoxWithConstraints(contentAlignment = Alignment.Center) {
            TerminalBigText(titleInitials(title).terminalCaps(), minOf(maxWidth, maxHeight) * LETTERS_SHARE, Modifier.clearAndSetSemantics {}, color)
        }
    }
}

/** [picture] in the middle, in its own sharp pixels. */
@Composable
private fun PixelPicture(picture: ImageBitmap, modifier: Modifier) {
    Spacer(
        modifier.drawBehind {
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

/** The ROM's icon: one already in memory shows in the first frame, and only a miss starts a load. */
@Composable
private fun rememberRomIcon(rom: Rom, art: GameArtSource): State<RomIcon?> {
    // Effects don't run in a preview
    val isPreview = LocalInspectionMode.current
    val romIcon = remember(rom.uri) { mutableStateOf(if (isPreview) PreviewRomLibrary.icon else art.cachedIcon(rom)) }
    if (romIcon.value == null) {
        LaunchedEffect(rom.uri) {
            romIcon.value = art.loadIcon(rom)
        }
    }
    return romIcon
}
