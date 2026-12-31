package me.magnum.melonds.ui.emulator.gbamascot

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GbaCompanionBattleSwitchTest {

    private val battleSwitch = GbaCompanionBattleSwitch()
    private var isFolderOpen = false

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
        isFolderOpen = battleSwitch.update(isInBattle, isFolderOpen)
    }

    private fun switchByPlayer() {
        battleSwitch.onPlayerSwitched()
        isFolderOpen = !isFolderOpen
    }
}
