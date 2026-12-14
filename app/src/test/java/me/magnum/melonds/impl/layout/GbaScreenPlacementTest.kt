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
    fun theOtherScreenFollowsEverySessionSwitch() {
        // DS to GBA, GBA to DS, GBA to firmware, firmware to GBA
        assertTrue(GbaScreenPlacement.keepsOtherScreenFree(current = false, isSessionKnown = true, system = RomSystem.GBA))
        assertFalse(GbaScreenPlacement.keepsOtherScreenFree(current = true, isSessionKnown = true, system = RomSystem.DS))
        assertFalse(GbaScreenPlacement.keepsOtherScreenFree(current = true, isSessionKnown = true, system = null))
        assertTrue(GbaScreenPlacement.keepsOtherScreenFree(current = false, isSessionKnown = true, system = RomSystem.GBA))
    }

    @Test
    fun aRomStillLoadingByUriKeepsTheCurrentState() {
        assertTrue(GbaScreenPlacement.keepsOtherScreenFree(current = true, isSessionKnown = false, system = null))
        assertFalse(GbaScreenPlacement.keepsOtherScreenFree(current = false, isSessionKnown = false, system = null))
    }

    @Test
    fun theGameMovesOnlyWhenItIsNotOnTheChosenDisplay() {
        assertEquals(2, GbaScreenPlacement.moveTargetDisplayId(chosenDisplayId = 2, currentDisplayId = 0))
        assertNull(GbaScreenPlacement.moveTargetDisplayId(chosenDisplayId = 2, currentDisplayId = 2))
        // A DS game, or a device with one screen
        assertNull(GbaScreenPlacement.moveTargetDisplayId(chosenDisplayId = null, currentDisplayId = 0))
    }

    @Test
    fun ourMenusOnTheOtherDisplayCloseWhoeverStartedTheGame() {
        val visible = listOf(
            // The library on the lower panel, with ROM details in the same task
            GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2),
            GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2),
            // Settings opened from the game, in the game's task
            GbaScreenPlacement.VisibleTask(taskId = 15, displayId = 0),
        )

        assertEquals(setOf(12), GbaScreenPlacement.tasksToClose(gameTaskId = 15, gameDisplayId = 0, visibleTasks = visible))
    }

    @Test
    fun aTaskOnTheGamesDisplayOrInTheGamesTaskStaysOpen() {
        val visible = listOf(GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2), GbaScreenPlacement.VisibleTask(taskId = 20, displayId = 0))

        // The game in the library's task on the lower panel
        assertEquals(setOf(20), GbaScreenPlacement.tasksToClose(gameTaskId = 12, gameDisplayId = 2, visibleTasks = visible))
        // The game shares the library's task, so nothing of ours is left on the other display
        assertEquals(emptySet<Int>(), GbaScreenPlacement.tasksToClose(gameTaskId = 12, gameDisplayId = 0, visibleTasks = visible.take(1)))
    }

    @Test
    fun theLibraryOpensAgainOnlyAfterAGbaGameStartedFromIt() {
        assertTrue(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = true, startedFromLibrary = true, isGameTaskRoot = true, isLibraryAlive = false))
        // A shortcut or a frontend: exit to whatever was there before
        assertFalse(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = true, startedFromLibrary = false, isGameTaskRoot = true, isLibraryAlive = false))
        // A DS game, also after a switch from GBA in the same activity
        assertFalse(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = false, startedFromLibrary = true, isGameTaskRoot = true, isLibraryAlive = false))
    }

    @Test
    fun theLibraryIsNotOpenedTwice() {
        // The game ran in the library's task, which shows the library when the game finishes
        assertFalse(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = true, startedFromLibrary = true, isGameTaskRoot = false, isLibraryAlive = false))
        // The player opened the library again with the app icon while the game ran
        assertFalse(GbaScreenPlacement.opensLibraryAtExit(keepsOtherScreenFree = true, startedFromLibrary = true, isGameTaskRoot = true, isLibraryAlive = true))
    }

    @Test
    fun aTaskWithALayoutEditorOrAnotherAppsRootStaysOpen() {
        val visible = listOf(
            // Backgrounds opened from a layout editor, which sits under it in the same task
            GbaScreenPlacement.VisibleTask(taskId = 30, displayId = 2, canClose = false),
            // Shortcut setup in the launcher's task
            GbaScreenPlacement.VisibleTask(taskId = 31, displayId = 2, canClose = false),
            GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2),
        )

        assertEquals(setOf(12), GbaScreenPlacement.tasksToClose(gameTaskId = 15, gameDisplayId = 0, visibleTasks = visible))
    }

    @Test
    fun aDsGameAfterAGbaGameOnTheSecondScreenGoesBackToDisplayZero() {
        assertEquals(0, GbaScreenPlacement.returnDisplayId(wasKeepingOtherScreenFree = true, keepsOtherScreenFree = false, dsWouldMoveToDefault = true))
        // Already on display 0, or on a display a DS game stays on (an external monitor)
        assertNull(GbaScreenPlacement.returnDisplayId(wasKeepingOtherScreenFree = true, keepsOtherScreenFree = false, dsWouldMoveToDefault = false))
        // A DS game that never followed a GBA game is left where it started, as before
        assertNull(GbaScreenPlacement.returnDisplayId(wasKeepingOtherScreenFree = false, keepsOtherScreenFree = false, dsWouldMoveToDefault = true))
        assertNull(GbaScreenPlacement.returnDisplayId(wasKeepingOtherScreenFree = true, keepsOtherScreenFree = true, dsWouldMoveToDefault = true))
    }
}
