package me.magnum.melonds.domain.model

import org.junit.Assert.assertEquals
import org.junit.Test

class PixelPaletteChoiceTest {

    // Installs and settings backups hold these
    private val storedValues = listOf("classic", "console_white", "console_black", "red", "yellow", "purple", "light_blue", "indigo", "wallpaper")

    @Test
    fun theStoredValuesStayTheSame() {
        assertEquals(storedValues, PixelPaletteChoice.entries.map { it.toPreferenceValue() })
    }

    @Test
    fun everyStoredValueReadsBack() {
        assertEquals(PixelPaletteChoice.entries, storedValues.map { PixelPaletteChoice.fromPreferenceValue(it, isWallpaperAvailable = true) })
    }

    @Test
    fun missingAndUnknownValuesAreClassic() {
        for (value in listOf(null, "", "green")) {
            assertEquals(PixelPaletteChoice.CLASSIC, PixelPaletteChoice.fromPreferenceValue(value, isWallpaperAvailable = true))
        }
    }

    @Test
    fun wallpaperIsClassicAndNotOfferedWhereItIsNotAvailable() {
        assertEquals(PixelPaletteChoice.CLASSIC, PixelPaletteChoice.fromPreferenceValue("wallpaper", isWallpaperAvailable = false))
        assertEquals(PixelPaletteChoice.entries.dropLast(1), PixelPaletteChoice.available(isWallpaperAvailable = false))
    }
}
