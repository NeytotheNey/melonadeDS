package me.magnum.melonds.ui.emulator.companion

import me.magnum.melonds.ui.emulator.companion.battlenetwork.FirstBattleNetworkGame
import me.magnum.melonds.ui.emulator.companion.battlenetwork.SecondBattleNetworkGame

internal object CompanionGames {
    // By the IDs that the native classes give
    private val games = mapOf<Int, CompanionGame<*>>(
        1 to FirstBattleNetworkGame,
        2 to SecondBattleNetworkGame,
    )

    fun find(id: Int): CompanionGame<*>? = games[id]
}
