package me.magnum.melonds.ui.common.terminal

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.luminance
import me.magnum.melonds.domain.model.TerminalAccent
import org.junit.Assert.assertTrue
import org.junit.Test

class TerminalColorsTest {
    @Test
    fun textOnTheGroundIsReadable() = forEachTheme { name, colors ->
        with(colors) {
            mapOf("ink" to ink, "text" to text, "dim" to dim, "segment" to segmentText, "danger" to danger, "DS" to dsTag, "GBA" to gbaTag).forEach { (role, color) ->
                assertReadable("$name $role", color, ground)
            }
        }
    }

    @Test
    fun textOnFillsIsReadable() = forEachTheme { name, colors ->
        with(colors) {
            assertReadable("$name on accent", onAccent, accent)
            assertReadable("$name on selected", onSelected, selected)
            assertReadable("$name row title", rowTitle, rowFill)
            assertReadable("$name row detail", rowDetail, rowFill)
            assertReadable("$name resume", resumeInk, resumeFill)
            assertReadable("$name play", accent, if (dark) ground else ink)
        }
    }

    private fun forEachTheme(check: (String, TerminalColors) -> Unit) {
        TerminalAccent.entries.forEach {
            check("dark $it", terminalColors(dark = true, it))
            check("light $it", terminalColors(dark = false, it))
            check("manila $it", terminalColors(dark = false, it, manila = true))
        }
    }

    private fun assertReadable(what: String, text: Color, background: Color) {
        val lighter = maxOf(text.luminance(), background.luminance())
        val darker = minOf(text.luminance(), background.luminance())
        val contrast = (lighter + 0.05f) / (darker + 0.05f)
        assertTrue("$what has a contrast of $contrast", contrast >= 4.5f)
    }
}
