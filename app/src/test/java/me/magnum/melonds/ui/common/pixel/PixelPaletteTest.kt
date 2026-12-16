package me.magnum.melonds.ui.common.pixel

import org.junit.Assert.assertEquals
import org.junit.Test

class PixelPaletteTest {

    @Test
    fun onlyTheLightPalettesNeedDarkSystemBarIcons() {
        val palettes = with(PixelPalettes) { listOf(CLASSIC, CONSOLE_WHITE, CONSOLE_BLACK, RED, YELLOW, PURPLE, LIGHT_BLUE, INDIGO) }
        val lightPalettes = with(PixelPalettes) { listOf(CONSOLE_WHITE, YELLOW, LIGHT_BLUE) }

        assertEquals(lightPalettes, palettes.filter { it.isLight })
    }
}
