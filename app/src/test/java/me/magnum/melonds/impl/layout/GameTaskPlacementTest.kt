package me.magnum.melonds.impl.layout

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GameTaskPlacementTest {

    @Test
    fun aStartFromOutsideOnTopOfOurLibraryMovesToItsOwnTask() {
        assertTrue(GameTaskPlacement.startsInOwnTask(hasSecondScreen = true, isTaskRoot = false, isFromOurUi = false))
    }

    @Test
    fun aStartFromOurUiStaysInTheLibrarysTask() {
        // A DS game from the library, which returns to the library at exit
        assertFalse(GameTaskPlacement.startsInOwnTask(hasSecondScreen = true, isTaskRoot = false, isFromOurUi = true))
    }

    @Test
    fun aGameAloneInItsTaskStaysThere() {
        assertFalse(GameTaskPlacement.startsInOwnTask(hasSecondScreen = true, isTaskRoot = true, isFromOurUi = false))
        assertFalse(GameTaskPlacement.startsInOwnTask(hasSecondScreen = true, isTaskRoot = true, isFromOurUi = true))
    }

    @Test
    fun aDeviceWithOneScreenKeepsTodaysTasks() {
        assertFalse(GameTaskPlacement.startsInOwnTask(hasSecondScreen = false, isTaskRoot = false, isFromOurUi = false))
        assertFalse(GameTaskPlacement.startsInOwnTask(hasSecondScreen = false, isTaskRoot = true, isFromOurUi = false))
    }
}
