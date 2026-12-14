package me.magnum.melonds.impl.layout

import me.magnum.melonds.domain.model.GbaGameScreen
import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class GbaScreenPlacementTest {

    @Test
    fun mainScreenIsDisplayZero() {
        assertEquals(0, GbaScreenPlacement.gameDisplayId(GbaGameScreen.MAIN, secondScreenId = 2))
    }

    @Test
    fun secondScreenIsTheSecondDisplay() {
        assertEquals(2, GbaScreenPlacement.gameDisplayId(GbaGameScreen.SECOND, secondScreenId = 2))
    }

    @Test
    fun withoutASecondScreenTheSettingIsIgnored() {
        assertNull(GbaScreenPlacement.gameDisplayId(GbaGameScreen.MAIN, secondScreenId = null))
        assertNull(GbaScreenPlacement.gameDisplayId(GbaGameScreen.SECOND, secondScreenId = null))
    }

    @Test
    fun onlyAGbaGameLeavesTheOtherDisplayFree() {
        assertFalse(GbaScreenPlacement.showsPresentation(RomSystem.GBA))
        assertTrue(GbaScreenPlacement.showsPresentation(RomSystem.DS))
        // Firmware, or a game not known yet
        assertTrue(GbaScreenPlacement.showsPresentation(null))
    }

    @Test
    fun theLibraryIsParkedOnlyWhenTheGameRunsInAnotherTask() {
        assertEquals(12, GbaScreenPlacement.parkedLibraryTaskId(libraryTaskId = 12, gameTaskId = 15))
        assertNull(GbaScreenPlacement.parkedLibraryTaskId(libraryTaskId = 12, gameTaskId = 12))
        assertNull(GbaScreenPlacement.parkedLibraryTaskId(libraryTaskId = GbaScreenPlacement.NO_TASK, gameTaskId = 15))
    }
}
