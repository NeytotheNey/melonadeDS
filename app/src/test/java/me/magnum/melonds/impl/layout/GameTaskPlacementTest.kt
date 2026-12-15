package me.magnum.melonds.impl.layout

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GameTaskPlacementTest {

    private fun startsInOwnTask(
        hasSecondScreen: Boolean = true,
        isEmulatorTaskBase: Boolean = false,
        isFromOurUi: Boolean = false,
        isRestartInOwnTask: Boolean = false,
        canPassOnRead: Boolean = true,
    ) = GameTaskPlacement.startsInOwnTask(hasSecondScreen, isEmulatorTaskBase, isFromOurUi, isRestartInOwnTask, canPassOnRead)

    @Test
    fun aStartFromOutsideInATaskTheLibraryStartedMovesToItsOwnTask() {
        // A shortcut on top of the library, or a frontend's start through the library, whose task keeps the library's base intent
        assertTrue(startsInOwnTask())
    }

    @Test
    fun aStartFromOurUiStaysInTheLibrarysTask() {
        // A DS game from the library, which returns to the library at exit
        assertFalse(startsInOwnTask(isFromOurUi = true))
    }

    @Test
    fun aGameInATaskTheEmulatorStartedStaysThere() {
        assertFalse(startsInOwnTask(isEmulatorTaskBase = true))
        assertFalse(startsInOwnTask(isEmulatorTaskBase = true, isFromOurUi = true))
    }

    @Test
    fun theRestartInAnOwnTaskNeverMovesAgain() {
        // Android kept the old task (screen pinning), so the restart landed in it again
        assertFalse(startsInOwnTask(isRestartInOwnTask = true))
    }

    @Test
    fun aStartWhoseReadGrantCannotBePassedOnStaysWhereItIs() {
        assertFalse(startsInOwnTask(canPassOnRead = false))
    }

    @Test
    fun aDeviceWithOneScreenKeepsTodaysTasks() {
        assertFalse(startsInOwnTask(hasSecondScreen = false))
    }
}
