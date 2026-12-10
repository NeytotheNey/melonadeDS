package me.magnum.melonds.impl.retroachievements

/** Decides when the metadata sync may run: only with a key and never during a game; games are counted, not flagged. */
class RomMetadataSyncGate {

    private var runningGames = 0

    fun canEnqueue(hasKey: Boolean): Boolean = hasKey && runningGames == 0

    /** Returns true if a sync may be there to cancel; without a key there's nothing to do. */
    fun onGameStarted(hasKey: Boolean): Boolean {
        runningGames++
        return hasKey
    }

    fun onGameEnded(hasKey: Boolean): Boolean {
        runningGames = (runningGames - 1).coerceAtLeast(0)
        return canEnqueue(hasKey)
    }
}
