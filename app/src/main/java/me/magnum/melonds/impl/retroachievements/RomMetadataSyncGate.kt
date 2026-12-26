package me.magnum.melonds.impl.retroachievements

/** Decides when the metadata sync may run: only with a source, which takes the player's Yes to downloading covers, and never during a game; games are counted, not flagged. */
class RomMetadataSyncGate {

    private var runningGames = 0

    fun canEnqueue(hasSource: Boolean): Boolean = hasSource && runningGames == 0

    /** Returns true if a sync may be there to cancel; without a source there's nothing to do. */
    fun onGameStarted(hasSource: Boolean): Boolean {
        runningGames++
        return hasSource
    }

    fun onGameEnded(hasSource: Boolean): Boolean {
        runningGames = (runningGames - 1).coerceAtLeast(0)
        return canEnqueue(hasSource)
    }
}
