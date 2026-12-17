package me.magnum.melonds.ui.common.pixel

import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.ReadOnlyComposable
import androidx.compose.runtime.compositionLocalOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.platform.LocalDensity
import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.ui.common.view.ControllerAppearance
import me.magnum.melonds.ui.common.view.PixelColors

/** A pixel UI color preset; [tiles] and [accent] are tile ramps that carry the ink drawn on them. */
@Immutable
data class PixelPalette(
    val background: Color,
    val muted: Color,
    val tiles: PixelColors,
    val accent: PixelColors,
    val focus: Color,
    val danger: Color,
) {
    /** Whether the [background] needs dark system bar icons on it. */
    val isLight: Boolean get() = background.luminance() > 0.5f
}

/** The hand-tuned palette presets. */
object PixelPalettes {
    val CLASSIC = palette(
        background = 0xFF1B1B22, muted = 0xFFB4B2A9, ink = 0xFFF1EFE8, inkShadow = 0xFF121218,
        tiles = longArrayOf(0xFF121218, 0xFF2C2C2A, 0xFF444441, 0xFF5F5E5A, 0xFF888780, 0xFFB4B2A9),
        accent = longArrayOf(0xFF412402, 0xFF633806, 0xFFBA7517, 0xFFEF9F27, 0xFFFAC775, 0xFFFAEEDA),
        accentInk = 0xFF412402, accentInkShadow = 0xFFFAC775, focus = 0xFFFAC775, danger = 0xFFF09595,
    )
    val CONSOLE_WHITE = palette(
        background = 0xFFE4E1DA, muted = 0xFF5F5E5A, ink = 0xFF2C2C2A, inkShadow = 0xFFF4F2EC,
        tiles = longArrayOf(0xFF3A3936, 0xFF7A7872, 0xFFA3A099, 0xFFC6C3BB, 0xFFDEDBD4, 0xFFF4F2EC),
        accent = longArrayOf(0xFF121218, 0xFF2C2C2A, 0xFF3A3A3E, 0xFF4A4A50, 0xFF6A6A72, 0xFF8A8A92),
        accentInk = 0xFFF1EFE8, accentInkShadow = 0xFF121218, focus = 0xFF185FA5, danger = 0xFFA32D2D,
    )
    val CONSOLE_BLACK = palette(
        background = 0xFF0E0E10, muted = 0xFFA8A8AE, ink = 0xFFF1EFE8, inkShadow = 0xFF000000,
        tiles = longArrayOf(0xFF000000, 0xFF18181B, 0xFF222226, 0xFF2E2E33, 0xFF48484F, 0xFF6A6A72),
        accent = longArrayOf(0xFF3A3936, 0xFF7A7872, 0xFFA3A099, 0xFFC6C3BB, 0xFFDEDBD4, 0xFFF4F2EC),
        accentInk = 0xFF2C2C2A, accentInkShadow = 0xFFF4F2EC, focus = 0xFF7FD3F5, danger = 0xFFF09595,
    )
    val RED = palette(
        background = 0xFF2A0E10, muted = 0xFFF0B8BA, ink = 0xFFFFF1F0, inkShadow = 0xFF1A0507,
        tiles = longArrayOf(0xFF1A0507, 0xFF4A1216, 0xFF6A1A1F, 0xFF8E2329, 0xFFB83A40, 0xFFE0767A),
        accent = longArrayOf(0xFF3A3936, 0xFF7A7872, 0xFFA3A099, 0xFFC6C3BB, 0xFFDEDBD4, 0xFFF4F2EC),
        accentInk = 0xFF2C2C2A, accentInkShadow = 0xFFF4F2EC, focus = 0xFFFFD166, danger = 0xFFFFE08A,
    )
    val YELLOW = palette(
        background = 0xFFF4E7A8, muted = 0xFF5E4B0A, ink = 0xFF2E2405, inkShadow = 0xFFFBF0C2,
        tiles = longArrayOf(0xFF4A3A06, 0xFF8A6D10, 0xFFC29A1C, 0xFFE5C24A, 0xFFF3DB7E, 0xFFFBF0C2),
        accent = longArrayOf(0xFF121218, 0xFF2C2C2A, 0xFF3A3A3E, 0xFF4A4A50, 0xFF6A6A72, 0xFF8A8A92),
        accentInk = 0xFFF1EFE8, accentInkShadow = 0xFF121218, focus = 0xFF185FA5, danger = 0xFFA32D2D,
    )
    val PURPLE = palette(
        background = 0xFF1A1230, muted = 0xFFC9BEEB, ink = 0xFFF3EEFF, inkShadow = 0xFF0D0819,
        tiles = longArrayOf(0xFF0D0819, 0xFF2A1F4A, 0xFF3A2B66, 0xFF4E3A8A, 0xFF6F59B5, 0xFFA08EDB),
        accent = longArrayOf(0xFF2A1F4A, 0xFF5A4A8A, 0xFF8E7CC6, 0xFFC6B9F0, 0xFFE1D9FA, 0xFFF6F2FF),
        accentInk = 0xFF1A1230, accentInkShadow = 0xFFF6F2FF, focus = 0xFFFFD166, danger = 0xFFFF9CA0,
    )
    val LIGHT_BLUE = palette(
        background = 0xFFD6ECF7, muted = 0xFF2D5A75, ink = 0xFF0B2A3D, inkShadow = 0xFFEEF8FD,
        tiles = longArrayOf(0xFF0E3A55, 0xFF2D6A8E, 0xFF5E9CC0, 0xFF9FCDE6, 0xFFC8E6F5, 0xFFEEF8FD),
        accent = longArrayOf(0xFF06182A, 0xFF0E2E4A, 0xFF17466E, 0xFF1F5F93, 0xFF3E86C0, 0xFF8FC0E6),
        accentInk = 0xFFEEF8FD, accentInkShadow = 0xFF06182A, focus = 0xFFB0322C, danger = 0xFFA32D2D,
    )
    val INDIGO = palette(
        background = 0xFF151627, muted = 0xFFAEB2D6, ink = 0xFFF1EFE8, inkShadow = 0xFF0E0F1A,
        tiles = longArrayOf(0xFF0E0F1A, 0xFF1F2133, 0xFF2E3150, 0xFF41456E, 0xFF5E6396, 0xFF8C91C2),
        accent = longArrayOf(0xFF0B3B2E, 0xFF145A45, 0xFF1F8A69, 0xFF3CC79A, 0xFF8EE6C6, 0xFFE0FAF0),
        accentInk = 0xFF0B3B2E, accentInkShadow = 0xFF8EE6C6, focus = 0xFF8EE6C6, danger = 0xFFF09595,
    )

    // Ramps run outline, lip, shadow, base, highlight, glint
    private fun palette(
        background: Long,
        muted: Long,
        ink: Long,
        inkShadow: Long,
        tiles: LongArray,
        accent: LongArray,
        accentInk: Long,
        accentInkShadow: Long,
        focus: Long,
        danger: Long,
    ): PixelPalette {
        return PixelPalette(Color(background), Color(muted), ramp(tiles, ink, inkShadow), ramp(accent, accentInk, accentInkShadow), Color(focus), Color(danger))
    }

    private fun ramp(colors: LongArray, ink: Long, inkShadow: Long): PixelColors {
        require(colors.size == 6)
        return PixelColors(colors[0].toInt(), colors[1].toInt(), colors[2].toInt(), colors[3].toInt(), colors[4].toInt(), colors[5].toInt(), ink.toInt(), inkShadow.toInt())
    }
}

/** The controller's A, B, X and Y colors, which stay the same in every palette. */
object PixelButtonColors {
    val A = ControllerAppearance.PIXEL_INPUT_COLORS.getValue(Input.A)
    val B = ControllerAppearance.PIXEL_INPUT_COLORS.getValue(Input.B)
    val X = ControllerAppearance.PIXEL_INPUT_COLORS.getValue(Input.X)
    val Y = ControllerAppearance.PIXEL_INPUT_COLORS.getValue(Input.Y)
    val RESUME = A
}

/** The color of text and icons and of their one-cell drop shadow, none if [shadow] is null. */
@Immutable
data class PixelInk(val color: Color, val shadow: Color?)

/** The ink a tile in these colors gives the text and icons on it. */
fun PixelColors.toInk() = PixelInk(Color(ink), Color(inkShadow))

private val LocalPixelPalette = staticCompositionLocalOf { PixelPalettes.CLASSIC }
private val LocalPixelTypography = staticCompositionLocalOf<PixelTypography?> { null }

/** The tile bitmaps shared below one [PixelTheme]. */
internal val LocalPixelTileCache = staticCompositionLocalOf { PixelTileCache() }

/** The ink for text and icons here: the palette's on the page, the tile's on a tile. */
val LocalPixelInk = compositionLocalOf { PixelPalettes.CLASSIC.tiles.toInk() }

/** Provides [palette] and the pixel typography to [content]. */
@Composable
fun PixelTheme(palette: PixelPalette = PixelPalettes.CLASSIC, content: @Composable () -> Unit) {
    val density = LocalDensity.current
    val typography = remember(density) { PixelTypography(density) }
    CompositionLocalProvider(
        LocalPixelPalette provides palette,
        LocalPixelTypography provides typography,
        LocalPixelTileCache provides remember { PixelTileCache() },
        LocalPixelInk provides palette.tiles.toInk(),
        content = content,
    )
}

object PixelTheme {
    val palette: PixelPalette
        @Composable @ReadOnlyComposable get() = LocalPixelPalette.current

    val typography: PixelTypography
        @Composable get() {
            val density = LocalDensity.current
            return LocalPixelTypography.current ?: remember(density) { PixelTypography(density) }
        }
}
