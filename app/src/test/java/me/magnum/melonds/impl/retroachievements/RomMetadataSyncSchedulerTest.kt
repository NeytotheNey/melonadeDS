package me.magnum.melonds.impl.retroachievements

import androidx.work.BackoffPolicy
import androidx.work.ExistingWorkPolicy
import androidx.work.WorkInfo
import me.magnum.melonds.common.workers.RomMetadataSyncWorker
import org.junit.Assert.assertEquals
import org.junit.Test
import java.util.UUID
import kotlin.time.Duration.Companion.minutes

class RomMetadataSyncSchedulerTest {

    private fun policy(state: WorkInfo.State, runAttemptCount: Int) =
        policyForNewGames(listOf(WorkInfo(UUID.randomUUID(), state, emptySet(), runAttemptCount = runAttemptCount)))

    @Test
    fun aFailedSyncTriesAgainAfterAMinuteAndGivesUpAfterAboutFourHours() {
        val workSpec = syncRequest().workSpec
        assertEquals(BackoffPolicy.EXPONENTIAL, workSpec.backoffPolicy)
        assertEquals(1.minutes.inWholeMilliseconds, workSpec.backoffDelayDuration)

        val waits = (0 until RomMetadataSyncWorker.MAX_RUN_ATTEMPTS - 1).map { workSpec.backoffDelayDuration shl it }
        assertEquals(255.minutes.inWholeMilliseconds, waits.sum())
    }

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
