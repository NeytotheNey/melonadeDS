package me.magnum.melonds.domain

import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.services.SaveFileClash
import me.magnum.melonds.domain.services.SaveFileClash.SaveFileUser
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.Date

class SaveFileClashTest {

    private val folder = "content://roms"

    private fun ds(fileName: String = "Game.nds", lastPlayed: Long? = null, saveDirectory: String? = folder) =
        SaveFileUser(fileName, RomSystem.DS, lastPlayed?.let { Date(it) }, saveDirectory)

    private fun gba(fileName: String = "Game.gba", lastPlayed: Long? = null, saveDirectory: String? = folder) =
        SaveFileUser(fileName, RomSystem.GBA, lastPlayed?.let { Date(it) }, saveDirectory)

    @Test
    fun playedDsGameKeepsTheSaveFromANewGbaGame() {
        val dsGame = ds(lastPlayed = 1000)

        assertEquals(dsGame, SaveFileClash.findOwner(gba(), listOf(dsGame)))
        assertNull(SaveFileClash.findOwner(dsGame, listOf(gba())))
    }

    @Test
    fun earlierPlayedGameKeepsTheSave() {
        val gbaGame = gba(lastPlayed = 1000)
        val dsGame = ds(lastPlayed = 2000)

        assertEquals(gbaGame, SaveFileClash.findOwner(dsGame, listOf(gbaGame)))
        assertNull(SaveFileClash.findOwner(gbaGame, listOf(dsGame)))
    }

    @Test
    fun neitherPlayedLetsTheFirstLaunchedOneStart() {
        assertNull(SaveFileClash.findOwner(gba(), listOf(ds())))
        assertNull(SaveFileClash.findOwner(ds(), listOf(gba())))
    }

    @Test
    fun otherSaveFolderIsNoClash() {
        assertNull(SaveFileClash.findOwner(gba(), listOf(ds(lastPlayed = 1000, saveDirectory = "content://other"))))
    }

    @Test
    fun unknownSaveFolderIsNoClash() {
        assertNull(SaveFileClash.findOwner(gba(saveDirectory = null), listOf(ds(lastPlayed = 1000))))
    }

    @Test
    fun sameSystemIsNoClash() {
        assertNull(SaveFileClash.findOwner(ds(fileName = "Game.dsi"), listOf(ds(lastPlayed = 1000))))
    }

    @Test
    fun otherNameIsNoClash() {
        assertNull(SaveFileClash.findOwner(gba(fileName = "Other.gba"), listOf(ds(lastPlayed = 1000))))
    }

    @Test
    fun saveNamesCompareWithoutCase() {
        assertTrue(SaveFileClash.hasSameSaveName("GAME.GBA", "game.nds"))
        assertFalse(SaveFileClash.hasSameSaveName("Game 2.gba", "Game.nds"))
        assertEquals(ds(fileName = "game.zip", lastPlayed = 1000), SaveFileClash.findOwner(gba(fileName = "GAME.gba"), listOf(ds(fileName = "game.zip", lastPlayed = 1000))))
    }
}
