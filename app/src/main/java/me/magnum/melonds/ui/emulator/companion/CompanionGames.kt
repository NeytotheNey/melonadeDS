package me.magnum.melonds.ui.emulator.companion

import me.magnum.melonds.ui.emulator.companion.battlenetwork.BattleNetworkGame

internal object CompanionGames {
    // By the IDs of GbaCompanion.cpp
    private val games = mapOf<Int, CompanionGame<*>>(
        1 to BattleNetworkGame,
    )

    fun find(id: Int): CompanionGame<*>? = games[id]
}
