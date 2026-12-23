package me.magnum.melonds.impl.retroachievements

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class RomMetadataSyncGateTest {

    private val gate = RomMetadataSyncGate()

    @Test
    fun withNoGameRunningOnlyASourceMatters() {
        assertTrue(gate.canEnqueue(hasSource = true))
        assertFalse(gate.canEnqueue(hasSource = false))
    }

    @Test
    fun startingAGameCancelsTheSyncIfThereCanBeOne() {
        assertTrue(RomMetadataSyncGate().onGameStarted(hasSource = true))
        assertFalse(RomMetadataSyncGate().onGameStarted(hasSource = false))
    }

    @Test
    fun nothingIsEnqueuedWhileAGameRuns() {
        gate.onGameStarted(hasSource = true)

        // A scan finishing late, or a key saved from the in-game settings
        assertFalse(gate.canEnqueue(hasSource = true))
    }

    @Test
    fun leavingTheGameEnqueuesASyncIfThereIsASource() {
        gate.onGameStarted(hasSource = true)

        assertTrue(gate.onGameEnded(hasSource = true))
        assertTrue(gate.canEnqueue(hasSource = true))
    }

    @Test
    fun leavingTheGameEnqueuesNothingWithoutASource() {
        gate.onGameStarted(hasSource = false)

        assertFalse(gate.onGameEnded(hasSource = false))
    }

    @Test
    fun aSourceAddedDuringTheGameIsPickedUpOnLeaving() {
        gate.onGameStarted(hasSource = false)

        assertFalse(gate.canEnqueue(hasSource = true))
        assertTrue(gate.onGameEnded(hasSource = true))
    }

    @Test
    fun aSourceRemovedDuringTheGameIsRespectedOnLeaving() {
        gate.onGameStarted(hasSource = true)

        assertFalse(gate.onGameEnded(hasSource = false))
    }

    @Test
    fun theOldGamesEndDoesNotLetTheSyncIntoTheNextGame() {
        gate.onGameStarted(hasSource = true)
        gate.onGameStarted(hasSource = true)

        assertFalse(gate.onGameEnded(hasSource = true))
        assertFalse(gate.canEnqueue(hasSource = true))

        assertTrue(gate.onGameEnded(hasSource = true))
    }

    @Test
    fun anExtraEndCannotCancelOutTheNextStart() {
        gate.onGameEnded(hasSource = true)

        gate.onGameStarted(hasSource = true)

        assertFalse(gate.canEnqueue(hasSource = true))
    }
}
