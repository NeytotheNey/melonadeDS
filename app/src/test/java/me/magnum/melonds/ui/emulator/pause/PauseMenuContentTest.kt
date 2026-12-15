package me.magnum.melonds.ui.emulator.pause

import me.magnum.melonds.ui.emulator.firmware.FirmwarePauseMenuOption
import me.magnum.melonds.ui.emulator.model.PauseMenu
import me.magnum.melonds.ui.emulator.rom.RomPauseMenuOption
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Test

class PauseMenuContentTest {

    @Test
    fun aGameOffersItsSettingsOnlyWhenTheMenuAllowsIt() {
        val allOptions = PauseMenuContent(PauseMenu("Game", RomPauseMenuOption.entries, false)).options
        val optionsOutsideLibrary = PauseMenuContent(PauseMenu("Game", RomPauseMenuOption.entries - RomPauseMenuOption.GAME_SETTINGS, false)).options

        assertEquals(RomPauseMenuOption.GAME_SETTINGS, allOptions[PauseEntry.GAME_SETTINGS])
        assertFalse(PauseEntry.GAME_SETTINGS in optionsOutsideLibrary)
    }

    @Test
    fun theFirmwareHasNoGameSettings() {
        assertFalse(PauseEntry.GAME_SETTINGS in PauseMenuContent(PauseMenu(null, FirmwarePauseMenuOption.entries, null)).options)
    }
}
