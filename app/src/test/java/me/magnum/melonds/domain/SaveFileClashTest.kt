package me.magnum.melonds.domain

import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.services.SaveFileClash
import me.magnum.melonds.domain.services.SaveFileClash.SaveFileUser
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class SaveFileClashTest {

    private val folder = "content://roms"

    private fun ds(fileName: String = "Game.nds", saveDirectory: String? = folder) = SaveFileUser(fileName, RomSystem.DS, saveDirectory)

    private fun gba(fileName: String = "Game.gba", saveDirectory: String? = folder) = SaveFileUser(fileName, RomSystem.GBA, saveDirectory)

    @Test
    fun bothGamesOfAClashAreRefused() {
        val dsGame = ds()
        val gbaGame = gba()

        assertEquals(dsGame, SaveFileClash.findClash(gbaGame, listOf(dsGame)))
        assertEquals(gbaGame, SaveFileClash.findClash(dsGame, listOf(gbaGame)))
    }

    @Test
    fun otherSaveFolderIsNoClash() {
        assertNull(SaveFileClash.findClash(gba(), listOf(ds(saveDirectory = "content://other"))))
    }

    @Test
    fun unknownSaveFolderIsNoClash() {
        assertNull(SaveFileClash.findClash(gba(saveDirectory = null), listOf(ds())))
    }

    @Test
    fun sameSystemIsNoClash() {
        assertNull(SaveFileClash.findClash(ds(fileName = "Game.dsi"), listOf(ds())))
    }

    @Test
    fun otherNameIsNoClash() {
        assertNull(SaveFileClash.findClash(gba(fileName = "Other.gba"), listOf(ds())))
    }

    @Test
    fun saveNamesCompareWithoutCase() {
        assertTrue(SaveFileClash.hasSameSaveName("GAME.GBA", "game.nds"))
        assertFalse(SaveFileClash.hasSameSaveName("Game 2.gba", "Game.nds"))
        assertEquals(ds(fileName = "game.zip"), SaveFileClash.findClash(gba(fileName = "GAME.gba"), listOf(ds(fileName = "game.zip"))))
    }
}
