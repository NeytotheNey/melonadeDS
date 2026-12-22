package me.magnum.melonds.impl.savestates

import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class SaveStateFileNamesTest {

    @Test
    fun dsSlotKeepsTheOldName() {
        assertEquals("Game.ml0", SaveStateFileNames.slotFileName("Game", RomSystem.DS, 0))
        assertEquals("Game.ml8", SaveStateFileNames.slotFileName("Game", RomSystem.DS, 8))
    }

    @Test
    fun gbaSlotCarriesTheSystem() {
        assertEquals("Game.gba.ml0", SaveStateFileNames.slotFileName("Game", RomSystem.GBA, 0))
        assertEquals("Game.gba.ml8", SaveStateFileNames.slotFileName("Game", RomSystem.GBA, 8))
    }

    @Test
    fun slotIsReadBackForEachSystem() {
        assertEquals(3, SaveStateFileNames.slotOf("Game.ml3", "Game", RomSystem.DS))
        assertEquals(3, SaveStateFileNames.slotOf("Game.gba.ml3", "Game", RomSystem.GBA))
    }

    @Test
    fun otherSystemsSlotsAreNotTheGamesSlots() {
        assertNull(SaveStateFileNames.slotOf("Game.gba.ml3", "Game", RomSystem.DS))
        assertNull(SaveStateFileNames.slotOf("Game.ml3", "Game", RomSystem.GBA))
    }

    @Test
    fun otherFilesAreNotSlots() {
        assertNull(SaveStateFileNames.slotOf("Game.ml9", "Game", RomSystem.DS))
        assertNull(SaveStateFileNames.slotOf("Game.ml10", "Game", RomSystem.DS))
        assertNull(SaveStateFileNames.slotOf("Game.mlx", "Game", RomSystem.DS))
        assertNull(SaveStateFileNames.slotOf("Game.sav", "Game", RomSystem.GBA))
        assertNull(SaveStateFileNames.slotOf("Other.ml1", "Game", RomSystem.DS))
        assertNull(SaveStateFileNames.slotOf("game.ml1", "Game", RomSystem.DS))
        assertNull(SaveStateFileNames.slotOf("Game 2.gba.ml1", "Game", RomSystem.GBA))
    }

    @Test
    fun nonAsciiDigitsAreNotSlots() {
        // Arabic-Indic two and fullwidth two
        assertNull(SaveStateFileNames.slotOf("Game.ml\u0662", "Game", RomSystem.DS))
        assertNull(SaveStateFileNames.slotOf("Game.gba.ml\uFF12", "Game", RomSystem.GBA))
    }

    @Test
    fun romNameWithRegexCharactersIsTakenLiterally() {
        assertEquals(1, SaveStateFileNames.slotOf("Game (USA) [!].ml1", "Game (USA) [!]", RomSystem.DS))
        assertNull(SaveStateFileNames.slotOf("GameX(USA).ml1", "Game.(USA)", RomSystem.DS))
    }
}
