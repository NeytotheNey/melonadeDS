package me.magnum.melonds.impl.retroachievements

import android.content.Context
import androidx.work.BackoffPolicy
import androidx.work.Constraints
import androidx.work.ExistingWorkPolicy
import androidx.work.NetworkType
import androidx.work.OneTimeWorkRequest
import androidx.work.OneTimeWorkRequestBuilder
import androidx.work.WorkInfo
import androidx.work.WorkManager
import kotlinx.coroutines.flow.first
import me.magnum.melonds.common.workers.RomMetadataSyncWorker
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.rcheevosapi.RAWebApiKeyStore
import java.util.concurrent.TimeUnit

// Short, as a new user waits for the first covers
private const val FIRST_RETRY_MINUTES = 1L

/** Replaces a sync that only waits to try again, which can take hours; a running one finds new games by itself, and one that never ran starts as soon as it may. */
internal fun policyForNewGames(syncs: List<WorkInfo>): ExistingWorkPolicy {
    val isWaitingToRetry = syncs.any { it.state == WorkInfo.State.ENQUEUED && it.runAttemptCount > 0 }
    return if (isWaitingToRetry) ExistingWorkPolicy.REPLACE else ExistingWorkPolicy.KEEP
}

/** The wait doubles with each try, up to [RomMetadataSyncWorker.MAX_RUN_ATTEMPTS] of them. */
internal fun syncRequest(): OneTimeWorkRequest {
    val constraints = Constraints.Builder()
        .setRequiredNetworkType(NetworkType.UNMETERED)
        .build()

    return OneTimeWorkRequestBuilder<RomMetadataSyncWorker>()
        .setConstraints(constraints)
        .setBackoffCriteria(BackoffPolicy.EXPONENTIAL, FIRST_RETRY_MINUTES, TimeUnit.MINUTES)
        .build()
}

/** Starts RomMetadataSyncWorker when there is something new to do; a running game, or no key and libretro off, schedules nothing. */
class RomMetadataSyncScheduler(
    private val context: Context,
    private val keyStore: RAWebApiKeyStore,
    private val settingsRepository: SettingsRepository,
) {

    private companion object {
        const val WORK_NAME = "rom_metadata_sync_worker"
    }

    // Also held around each WorkManager call, whose operations run in order, so a late scan cannot enqueue after a game's cancel
    private val gate = RomMetadataSyncGate()

    /** Stops any sync while the game runs; saved rows and art stay. */
    fun onGameStarted() {
        synchronized(gate) {
            if (gate.onGameStarted(hasSource())) {
                cancelSync()
            }
        }
    }

    /** Reschedules the sync that was cancelled or requested during the game. */
    fun onGameEnded() {
        synchronized(gate) {
            if (gate.onGameEnded(hasSource())) {
                enqueue(ExistingWorkPolicy.KEEP)
            }
        }
    }

    /** A scan leaves a waiting or running sync alone, except that [hasNewGames] don't wait for a failed sync's next try. */
    suspend fun onRomScanFinished(hasNewGames: Boolean) {
        // Read before taking the lock, as it can be slow; if the sync has started since, a restart costs it little
        val syncs = if (hasNewGames) WorkManager.getInstance(context).getWorkInfosForUniqueWorkFlow(WORK_NAME).first() else emptyList()
        schedule(policyForNewGames(syncs))
    }

    /** Restarts the running sync because it began with the old key or before the refresh. */
    fun onKeySavedOrRefreshRequested() {
        schedule(ExistingWorkPolicy.REPLACE)
    }

    /** Restarts the running sync, which began with the ROMs' old games. */
    fun onManualMatchChanged() {
        schedule(ExistingWorkPolicy.REPLACE)
    }

    /** Stops the running sync, which may be using the source that was removed or turned off, and starts one with what's left. */
    fun onSourcesChanged() {
        synchronized(gate) {
            cancelSync()
            schedule(ExistingWorkPolicy.REPLACE)
        }
    }

    fun cancelSync() {
        WorkManager.getInstance(context).cancelUniqueWork(WORK_NAME)
    }

    private fun hasSource(): Boolean = settingsRepository.isLibretroMetadataEnabled() || keyStore.getApiKey() != null

    private fun schedule(policy: ExistingWorkPolicy) {
        synchronized(gate) {
            if (gate.canEnqueue(hasSource())) {
                enqueue(policy)
            }
        }
    }

    private fun enqueue(policy: ExistingWorkPolicy) {
        WorkManager.getInstance(context).enqueueUniqueWork(WORK_NAME, policy, syncRequest())
    }
}
