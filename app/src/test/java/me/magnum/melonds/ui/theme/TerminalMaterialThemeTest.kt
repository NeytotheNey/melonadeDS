package me.magnum.melonds.ui.theme

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.graphics.toArgb
import me.magnum.melonds.domain.model.TerminalAccent
import me.magnum.melonds.ui.common.terminal.TerminalColors
import me.magnum.melonds.ui.common.terminal.terminalAccentColor
import me.magnum.melonds.ui.common.terminal.terminalColors
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class TerminalMaterialThemeTest {
    // Gradle runs unit tests in the module directory, but the IDE may use the repo root
    private val moduleDir = listOf(File("."), File("app")).first { File(it, "src/main/res/xml").isDirectory }

    @Test
    fun theXmlColorsAreTheTerminalColors() {
        val light = xmlColors("values")
        assertThemeColors(terminalColors(dark = false, TerminalAccent.MELON), light)
        assertThemeColors(terminalColors(dark = true, TerminalAccent.MELON), light + xmlColors("values-night"))
        val manila = light + mapOf(
            "terminalGround" to light.getValue("terminalManilaGround"),
            "terminalRaised" to light.getValue("terminalManilaGround"),
            "terminalLine" to light.getValue("terminalManilaLine"),
            "terminalCellOff" to light.getValue("terminalManilaCellOff"),
            "terminalDanger" to light.getValue("terminalManilaDanger"),
        )
        assertThemeColors(terminalColors(dark = false, TerminalAccent.MELON, manila = true), manila)
        TerminalAccent.entries.forEach {
            assertEquals(terminalAccentColor(it).hex(), light["terminal${it.name.lowercase().replaceFirstChar(Char::uppercase)}"])
        }
    }

    @Test
    fun textIsReadableInEveryThemeAndAccent() {
        for ((dark, manila) in listOf(true to false, false to false, false to true)) {
            TerminalAccent.entries.forEach { accent ->
                with(terminalColorScheme(terminalColors(dark, accent, manila))) {
                    listOf(surface, surfaceContainerHigh).forEach { ground ->
                        listOf(primary, secondary, tertiary, error, onSurface, onSurfaceVariant).forEach { assertReadable(it, ground) }
                    }
                    assertReadable(onPrimary, primary)
                    assertReadable(onPrimaryContainer, primaryContainer)
                    assertReadable(onSecondaryContainer, secondaryContainer)
                    assertReadable(onError, error)
                    assertReadable(inverseOnSurface, inverseSurface)
                    assertReadable(inversePrimary, inverseSurface)
                }
            }
        }
    }

    private fun assertThemeColors(colors: TerminalColors, xml: Map<String, String>) {
        val expected = mapOf(
            "terminalGround" to colors.ground,
            "terminalText" to colors.text,
            "terminalInk" to colors.ink,
            "terminalDim" to colors.dim,
            "terminalLine" to colors.line,
            "terminalCellOff" to colors.cellOff,
            "terminalRaised" to terminalColorScheme(colors).surfaceContainerHigh,
            "terminalOnAccent" to colors.onAccent,
            "terminalDanger" to colors.danger,
        )
        assertEquals(expected.mapValues { it.value.hex() }, xml.filterKeys(expected::containsKey))
    }

    private fun xmlColors(folder: String): Map<String, String> {
        val text = File(moduleDir, "src/main/res/$folder/colors_terminal.xml").readText()
        return Regex("<color name=\"(\\w+)\">(#\\w+)</color>").findAll(text).associate { it.groupValues[1] to it.groupValues[2] }
    }

    private fun Color.hex() = "#%06X".format(toArgb() and 0xFFFFFF)

    private fun assertReadable(text: Color, background: Color) {
        val lighter = maxOf(text.luminance(), background.luminance())
        val darker = minOf(text.luminance(), background.luminance())
        val contrast = (lighter + 0.05f) / (darker + 0.05f)
        assertTrue("${text.hex()} on ${background.hex()} has a contrast of $contrast", contrast >= 4.5f)
    }
}
