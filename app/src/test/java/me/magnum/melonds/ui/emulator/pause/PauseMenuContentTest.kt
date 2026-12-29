package me.magnum.melonds.ui.emulator.pause

import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.emulator.model.PauseMenu
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Test

class PauseMenuContentTest {

    @Test
    fun aGameOffersItsSettingsOnlyWhenTheMenuAllowsIt() {
        val allOptions = PauseMenuContent(PauseMenu("Game", RomPauseMenuOption.entries, false, RomSystem.DS)).options
        val optionsOutsideLibrary = PauseMenuContent(PauseMenu("Game", RomPauseMenuOption.entries - RomPauseMenuOption.GAME_SETTINGS, false, RomSystem.DS)).options

        assertEquals(RomPauseMenuOption.GAME_SETTINGS, allOptions[PauseEntry.GAME_SETTINGS])
        assertFalse(PauseEntry.GAME_SETTINGS in optionsOutsideLibrary)
    }

    @Test
    fun aGbaGamesMoveTakesThePlaceOfSwapScreens() {
        val options = PauseMenuContent(PauseMenu("Game", listOf(RomPauseMenuOption.MOVE_TO_OTHER_SCREEN), false, RomSystem.GBA)).options

        assertEquals(RomPauseMenuOption.MOVE_TO_OTHER_SCREEN, options[PauseEntry.SWAP_SCREENS])
    }

    @Test
    fun theFirmwareHasNoGameSettings() {
        assertFalse(PauseEntry.GAME_SETTINGS in PauseMenuContent(PauseMenu(null, FirmwarePauseMenuOption.entries, null, null)).options)
    }

    @Test
    fun theFirmwareHasNoMultiplayer() {
        assertFalse(PauseEntry.MULTIPLAYER in PauseMenuContent(PauseMenu(null, FirmwarePauseMenuOption.entries, null, null)).options)
    }
}
