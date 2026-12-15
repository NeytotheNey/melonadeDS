package me.magnum.melonds.ui.romdetails

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/** Checks the view model's GBA handling of the Mods tab in its source, as building it needs every repository. */
class RomDetailsViewModelGbaTest {

    // Gradle runs unit tests from the module directory; the fallback is for a runner started from the project root
    private val moduleDir = listOf(File("."), File("app")).first { File(it, "src/main/res/xml").isDirectory }

    private val source = File(moduleDir, "src/main/java/me/magnum/melonds/ui/romdetails/RomDetailsViewModel.kt").readText()

    // A GBA game's scripts offer GBA layouts, so the layouts are read for the ROM's own system
    @Test
    fun scriptLayoutChoicesComeFromTheRomsSystem() {
        val uiState = source.substringAfter("val romConfigUiState by lazy").substringBefore("fun refreshLuaScriptsHardcoreState")

        assertTrue(uiState.contains("layoutsRepository.getLayouts(_rom.value.system)"))
        assertFalse(uiState.contains("getLayouts(RomSystem.DS)"))
    }
}
