package me.magnum.melonds.impl.roms

import android.net.FakeUri
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import org.junit.Assert.assertEquals
import org.junit.Test

class OldRomRemovalTest {

    private val oldRoms = listOf("a.nds", "b.nds").map {
        Rom(
            name = "Game",
            developerName = "Dev",
            fileName = it,
            uri = FakeUri("old/$it"),
            parentTreeUri = null,
            config = RomConfig(),
            isDsiWareTitle = false,
            retroAchievementsHash = "abc",
        )
    }

    private fun select(isListingComplete: Boolean = true, hasListedGames: Boolean = true, unreadFileNames: Set<String> = emptySet()): List<String> {
        return selectRemovableOldRoms(oldRoms, isListingComplete, hasListedGames, unreadFileNames).map { it.fileName }
    }

    @Test
    fun entriesNotFoundInTheNewFolderGo() {
        assertEquals(listOf("a.nds", "b.nds"), select())
    }

    @Test
    fun anIncompleteListingDropsNothing() {
        assertEquals(emptyList<String>(), select(isListingComplete = false))
    }

    @Test
    fun aListingWithoutGamesDropsNothing() {
        assertEquals(emptyList<String>(), select(hasListedGames = false))
    }

    @Test
    fun anEntryWithTheNameOfAnUnreadFileStays() {
        assertEquals(listOf("b.nds"), select(unreadFileNames = setOf("a.nds", "a.sav")))
    }
}
