package me.magnum.melonds.ui.romdetails

import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/**
 * Checks RomDetailsViewModel's handling of RomConfigUpdateEvent.WideViewWidthUpdate in its source, like the native field checks in
 * SharedPreferencesSettingsRepositoryTest, since building the view model needs every one of its repositories
 */
class RomDetailsViewModelWidescreenTest {

    // Gradle runs unit tests from the module directory; the fallback is for a runner started from the project root
    private val moduleDir = listOf(File("."), File("app")).first { File(it, "src/main/res/xml").isDirectory }

    // Switching off (a null width) stores wideOff, so the game stays off while the global default is on; a width stores it with wideOff cleared
    @Test
    fun wideViewWidthUpdateStoresTheWidthAndWhetherItIsOff() {
        val source = File(moduleDir, "src/main/java/me/magnum/melonds/ui/romdetails/RomDetailsViewModel.kt").readText()
        val branch = source.substringAfter("is RomConfigUpdateEvent.WideViewWidthUpdate ->").substringBefore("is RomConfigUpdateEvent.")

        assertTrue(branch.contains("val width = event.newWideViewWidth"))
        assertTrue(branch.contains("mods.copy(wideViewWidth = width, wideOff = width == null)"))
    }
}
