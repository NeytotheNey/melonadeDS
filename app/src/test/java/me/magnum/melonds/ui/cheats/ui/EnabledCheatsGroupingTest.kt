package me.magnum.melonds.ui.cheats.ui

import me.magnum.melonds.domain.model.Cheat
import me.magnum.melonds.domain.model.CheatInFolder
import org.junit.Assert.assertEquals
import org.junit.Test

class EnabledCheatsGroupingTest {
    private fun cheat(id: Long, folder: String, enabled: Boolean = true) = CheatInFolder(Cheat(id, 0, "Cheat $id", null, "$id", enabled), folder)

    private fun List<CheatInFolder>.ids() = map { it.cheat.id }

    @Test
    fun aCheatEnabledLastJoinsItsFolder() {
        val cheats = listOf(cheat(1, "Items"), cheat(2, "Battle"), cheat(3, "Items"))

        assertEquals(listOf(1L, 3L, 2L), cheats.groupedByFolder().ids())
    }

    @Test
    fun turningACheatOffMovesNothing() {
        val cheats = listOf(cheat(1, "Items"), cheat(2, "Battle"), cheat(3, "Items"))
        val changed = listOf(cheat(1, "Items", enabled = false), cheat(2, "Battle"), cheat(3, "Items"))

        assertEquals(cheats.groupedByFolder().ids(), changed.groupedByFolder().ids())
    }
}
