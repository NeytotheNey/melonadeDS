package me.magnum.melonds.ui.common.pixel

import android.content.Context
import android.os.Build
import androidx.annotation.ColorInt
import androidx.annotation.RequiresApi
import androidx.compose.ui.graphics.Color
import com.google.android.material.color.DynamicColors
import me.magnum.melonds.domain.model.PixelPaletteChoice
import me.magnum.melonds.ui.common.view.PixelColors

private const val BLACK = 0xFF000000.toInt()
private const val TILE_INK = 0xFFF1EFE8.toInt()
private val DANGER = Color(0xFFF09595)

/** The colors of this choice, the wallpaper's being the system's current ones. */
fun PixelPaletteChoice.toPixelPalette(context: Context): PixelPalette = when (this) {
    PixelPaletteChoice.CLASSIC -> PixelPalettes.CLASSIC
    PixelPaletteChoice.CONSOLE_WHITE -> PixelPalettes.CONSOLE_WHITE
    PixelPaletteChoice.CONSOLE_BLACK -> PixelPalettes.CONSOLE_BLACK
    PixelPaletteChoice.RED -> PixelPalettes.RED
    PixelPaletteChoice.YELLOW -> PixelPalettes.YELLOW
    PixelPaletteChoice.PURPLE -> PixelPalettes.PURPLE
    PixelPaletteChoice.LIGHT_BLUE -> PixelPalettes.LIGHT_BLUE
    PixelPaletteChoice.INDIGO -> PixelPalettes.INDIGO
    PixelPaletteChoice.WALLPAPER -> if (DynamicColors.isDynamicColorAvailable()) systemWallpaperPalette(context) else PixelPalettes.CLASSIC
}

@RequiresApi(Build.VERSION_CODES.S)
private fun systemWallpaperPalette(context: Context) = wallpaperPalette(
    accent50 = context.getColor(android.R.color.system_accent1_50),
    accent200 = context.getColor(android.R.color.system_accent1_200),
    accent400 = context.getColor(android.R.color.system_accent1_400),
    accent600 = context.getColor(android.R.color.system_accent1_600),
    accent800 = context.getColor(android.R.color.system_accent1_800),
    accent900 = context.getColor(android.R.color.system_accent1_900),
    background = context.getColor(android.R.color.system_neutral1_900),
    neutral200 = context.getColor(android.R.color.system_neutral2_200),
    neutral300 = context.getColor(android.R.color.system_neutral2_300),
    neutral500 = context.getColor(android.R.color.system_neutral2_500),
    neutral700 = context.getColor(android.R.color.system_neutral2_700),
    neutral800 = context.getColor(android.R.color.system_neutral2_800),
)

/** The palette made from a wallpaper's accent1 and neutral2 tones, on its darkest neutral1 tone as the [background]. */
internal fun wallpaperPalette(
    @ColorInt accent50: Int,
    @ColorInt accent200: Int,
    @ColorInt accent400: Int,
    @ColorInt accent600: Int,
    @ColorInt accent800: Int,
    @ColorInt accent900: Int,
    @ColorInt background: Int,
    @ColorInt neutral200: Int,
    @ColorInt neutral300: Int,
    @ColorInt neutral500: Int,
    @ColorInt neutral700: Int,
    @ColorInt neutral800: Int,
): PixelPalette {
    val tileOutline = midpoint(background, BLACK)
    return PixelPalette(
        background = Color(background),
        muted = Color(neutral200),
        tiles = PixelColors(
            outline = tileOutline,
            lip = neutral800,
            shadow = midpoint(neutral800, neutral700),
            base = neutral700,
            highlight = neutral500,
            glint = neutral300,
            ink = TILE_INK,
            inkShadow = tileOutline,
        ),
        // The 400 base keeps the dark tab text readable, which 500 would not
        accent = PixelColors(
            outline = accent900,
            lip = accent800,
            shadow = accent600,
            base = accent400,
            highlight = accent200,
            glint = accent50,
            ink = accent900,
            inkShadow = accent200,
        ),
        focus = Color(accent200),
        danger = DANGER,
    )
}

private fun midpoint(@ColorInt a: Int, @ColorInt b: Int): Int {
    fun channel(shift: Int) = (((a ushr shift) and 0xFF) + ((b ushr shift) and 0xFF)) / 2 shl shift
    return BLACK or channel(16) or channel(8) or channel(0)
}
