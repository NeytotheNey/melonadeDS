package me.magnum.melonds.ui.emulator.companion

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ScreenSwitchTest {

    private val screenSwitch = ScreenSwitch()
    private var openScreen = MAP
    private val isFolderOpen get() = openScreen == FOLDER

    @Test
    fun aBattleOpensTheFolderAndItsEndTheMap() {
        repeat(2) {
            update(isInBattle = true)
            assertTrue(isFolderOpen)
            update(isInBattle = false)
            assertFalse(isFolderOpen)
        }
    }

    @Test
    fun nothingSwitchesWithinABattleOrOutsideOfOne() {
        update(isInBattle = false)
        assertFalse(isFolderOpen)
        repeat(3) {
            update(isInBattle = true)
            assertTrue(isFolderOpen)
        }
    }

    @Test
    fun aFolderThatWasOpenStaysOpen() {
        switchByPlayer()
        update(isInBattle = true)
        assertTrue(isFolderOpen)
        update(isInBattle = false)
        assertTrue(isFolderOpen)
    }

    @Test
    fun thePlayersMapStaysForTheBattleAndTheNextOneSwitchesAgain() {
        update(isInBattle = true)
        switchByPlayer()
        update(isInBattle = true)
        assertFalse(isFolderOpen)
        update(isInBattle = false)
        assertFalse(isFolderOpen)
        update(isInBattle = true)
        assertTrue(isFolderOpen)
        update(isInBattle = false)
        assertFalse(isFolderOpen)
    }

    @Test
    fun aFolderThePlayerOpenedAgainInTheBattleStaysOpen() {
        update(isInBattle = true)
        switchByPlayer()
        switchByPlayer()
        update(isInBattle = false)
        assertTrue(isFolderOpen)
    }

    @Test
    fun aFirstMomentInABattleCountsAsItsStart() {
        update(isInBattle = true)
        assertTrue(isFolderOpen)
    }

    private fun update(isInBattle: Boolean) {
        openScreen = screenSwitch.update(if (isInBattle) FOLDER else null, openScreen)
    }

    private fun switchByPlayer() {
        screenSwitch.onPlayerSwitched()
        openScreen = if (isFolderOpen) MAP else FOLDER
    }

    private companion object {
        const val MAP = 0
        const val FOLDER = 1
    }
}
