package me.magnum.melonds.ui.common.pixel

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.luminance
import me.magnum.melonds.ui.common.view.PixelColors
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class WallpaperPaletteTest {

    // The system colors of a Retroid Pocket Duo with an orange wallpaper
    private val orange = wallpaperPalette(
        accent50 = 0xFFFFEDE7.toInt(), accent200 = 0xFFFFB59A.toInt(), accent400 = 0xFFCA7D60.toInt(),
        accent600 = 0xFF8F4C33.toInt(), accent800 = 0xFF55200A.toInt(), accent900 = 0xFF380D00.toInt(),
        background = 0xFF231A16.toInt(),
        neutral200 = 0xFFD8C2BB.toInt(), neutral300 = 0xFFBBA7A0.toInt(), neutral500 = 0xFF85736D.toInt(),
        neutral700 = 0xFF53433E.toInt(), neutral800 = 0xFF3B2D29.toInt(),
    )

    // Those of a Pixel 8 with a gray wallpaper, whose accent is as gray as its neutrals
    private val gray = wallpaperPalette(
        accent50 = 0xFFF1F1F1.toInt(), accent200 = 0xFFC6C6C6.toInt(), accent400 = 0xFF919191.toInt(),
        accent600 = 0xFF5E5E5E.toInt(), accent800 = 0xFF303030.toInt(), accent900 = 0xFF1B1B1B.toInt(),
        background = 0xFF1B1B1B.toInt(),
        neutral200 = 0xFFC6C6C6.toInt(), neutral300 = 0xFFABABAB.toInt(), neutral500 = 0xFF777777.toInt(),
        neutral700 = 0xFF474747.toInt(), neutral800 = 0xFF303030.toInt(),
    )

    @Test
    fun theTonesGoToTheirRoles() {
        assertEquals(
            PixelPalette(
                background = Color(0xFF231A16),
                muted = Color(0xFFD8C2BB),
                tiles = colors(0xFF110D0B, 0xFF3B2D29, 0xFF473833, 0xFF53433E, 0xFF85736D, 0xFFBBA7A0, ink = 0xFFF1EFE8, inkShadow = 0xFF110D0B),
                accent = colors(0xFF380D00, 0xFF55200A, 0xFF8F4C33, 0xFFCA7D60, 0xFFFFB59A, 0xFFFFEDE7, ink = 0xFF380D00, inkShadow = 0xFFFFB59A),
                focus = Color(0xFFFFB59A),
                danger = Color(0xFFF09595),
            ),
            orange,
        )
    }

    @Test
    fun textIsReadable() {
        for ((name, palette) in mapOf("orange" to orange, "gray" to gray)) {
            assertReadable("$name tile ink", palette.tiles.ink, palette.tiles.base)
            assertReadable("$name accent ink", palette.accent.ink, palette.accent.base)
            assertReadable("$name muted", palette.muted, palette.background)
        }
    }

    private fun colors(outline: Long, lip: Long, shadow: Long, base: Long, highlight: Long, glint: Long, ink: Long, inkShadow: Long): PixelColors {
        return PixelColors(outline.toInt(), lip.toInt(), shadow.toInt(), base.toInt(), highlight.toInt(), glint.toInt(), ink.toInt(), inkShadow.toInt())
    }

    private fun assertReadable(what: String, text: Int, surface: Int) = assertReadable(what, Color(text), Color(surface))

    // The WCAG contrast ratio, which asks for 4.5 for text
    private fun assertReadable(what: String, text: Color, surface: Color) {
        val luminances = listOf(text.luminance(), surface.luminance()).sorted()
        val contrast = (luminances[1] + 0.05f) / (luminances[0] + 0.05f)
        println("$what: %.2f".format(contrast))
        assertTrue("$what: $contrast", contrast >= 4.5f)
    }
}
