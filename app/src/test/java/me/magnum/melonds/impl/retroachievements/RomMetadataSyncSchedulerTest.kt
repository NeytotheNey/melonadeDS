package me.magnum.melonds.impl.retroachievements

import androidx.work.ExistingWorkPolicy
import androidx.work.WorkInfo
import org.junit.Assert.assertEquals
import org.junit.Test
import java.util.UUID

class RomMetadataSyncSchedulerTest {

    private fun policy(state: WorkInfo.State, runAttemptCount: Int) =
        policyForNewGames(listOf(WorkInfo(UUID.randomUUID(), state, emptySet(), runAttemptCount = runAttemptCount)))

    @Test
    fun newGamesDoNotWaitForTheNextTryOfAFailedSync() {
        assertEquals(ExistingWorkPolicy.REPLACE, policy(WorkInfo.State.ENQUEUED, runAttemptCount = 1))
        assertEquals(ExistingWorkPolicy.REPLACE, policy(WorkInfo.State.ENQUEUED, runAttemptCount = 4))
    }

    @Test
    fun aFirstRunWaitingForItsNetworkStays() {
        assertEquals(ExistingWorkPolicy.KEEP, policy(WorkInfo.State.ENQUEUED, runAttemptCount = 0))
    }

    @Test
    fun aRunningSyncGoesOnWhicheverTryItIs() {
        assertEquals(ExistingWorkPolicy.KEEP, policy(WorkInfo.State.RUNNING, runAttemptCount = 1))
        assertEquals(ExistingWorkPolicy.KEEP, policy(WorkInfo.State.RUNNING, runAttemptCount = 3))
    }

    @Test
    fun withNoSyncOrAFinishedOneThereIsNothingToReplace() {
        assertEquals(ExistingWorkPolicy.KEEP, policyForNewGames(emptyList()))
        listOf(WorkInfo.State.SUCCEEDED, WorkInfo.State.FAILED, WorkInfo.State.CANCELLED).forEach {
            assertEquals(ExistingWorkPolicy.KEEP, policy(it, runAttemptCount = 2))
        }
    }
}
