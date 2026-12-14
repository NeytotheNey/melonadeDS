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
    fun ourTasksOnTheOtherDisplayAreParkedWhoeverStartedTheGame() {
        val visible = listOf(
            // The library on the lower panel, with ROM details in the same task
            GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2),
            GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2),
            // Settings opened from the game, in the game's task
            GbaScreenPlacement.VisibleTask(taskId = 15, displayId = 0),
        )

        assertEquals(setOf(12), GbaScreenPlacement.tasksToPark(gameTaskId = 15, gameDisplayId = 0, visibleTasks = visible))
    }

    @Test
    fun aTaskOnTheGamesDisplayOrInTheGamesTaskIsNotParked() {
        val visible = listOf(GbaScreenPlacement.VisibleTask(taskId = 12, displayId = 2), GbaScreenPlacement.VisibleTask(taskId = 20, displayId = 0))

        // The game in the library's task on the lower panel
        assertEquals(setOf(20), GbaScreenPlacement.tasksToPark(gameTaskId = 12, gameDisplayId = 2, visibleTasks = visible))
        // The game shares the library's task, so nothing of ours is left on the other display
        assertEquals(emptySet<Int>(), GbaScreenPlacement.tasksToPark(gameTaskId = 12, gameDisplayId = 0, visibleTasks = visible.take(1)))
    }

    @Test
    fun onlyTasksStillOursComeBack() {
        // Task 13 closed from the recents; its id could belong to another app later
        assertEquals(setOf(12), GbaScreenPlacement.tasksToReturn(parkedTaskIds = setOf(12, 13), ownTaskIds = setOf(12, 15)))
        assertEquals(emptySet<Int>(), GbaScreenPlacement.tasksToReturn(parkedTaskIds = setOf(13), ownTaskIds = emptySet()))
    }
}
