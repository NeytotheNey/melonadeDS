package me.magnum.melonds.common.workers

import android.content.Context
import androidx.hilt.work.HiltWorker
import androidx.work.CoroutineWorker
import androidx.work.WorkerParameters
import dagger.assisted.Assisted
import dagger.assisted.AssistedInject
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.withContext
import me.magnum.melonds.database.daos.RAGameMetadataDao
import me.magnum.melonds.database.entities.retroachievements.RAGameMetadataEntity
import me.magnum.melonds.domain.model.RomScanningStatus
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.repositories.RetroAchievementsRepository
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.libretro.LibretroArtTracker
import me.magnum.melonds.impl.libretro.LibretroRomReader
import me.magnum.melonds.impl.libretro.LibretroSync
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtStore
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncPlanner
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncPlanner.ArtAction
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncPlanner.ArtDownloadTracker
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncPlanner.FetchDecision
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncPlanner.NotFoundHoldBack
import me.magnum.rcheevosapi.RAWebApi
import me.magnum.rcheevosapi.RAWebApiKeyStore
import me.magnum.rcheevosapi.model.RAGameId

/** Fills the metadata cache from RetroAchievements, if there is a key, and then from libretro, storing as it goes so a stopped run loses nothing. */
@HiltWorker
class RomMetadataSyncWorker @AssistedInject constructor(
    @Assisted appContext: Context,
    @Assisted workerParams: WorkerParameters,
    private val keyStore: RAWebApiKeyStore,
    private val romsRepository: RomsRepository,
    private val retroAchievementsRepository: RetroAchievementsRepository,
    private val raWebApi: RAWebApi,
    private val gameMetadataDao: RAGameMetadataDao,
    private val artStore: RetroAchievementsArtStore,
    private val settingsRepository: SettingsRepository,
    private val libretroRomReader: LibretroRomReader,
    private val libretroSync: LibretroSync,
) : CoroutineWorker(appContext, workerParams) {

    internal companion object {
        // RetroAchievements publishes no rate limit but asks clients not to hammer it, and this runs in the background anyway
        private const val DELAY_BETWEEN_API_CALLS_MS = 500L
        private const val MAX_CONCURRENT_ART_DOWNLOADS = 2
        private const val GAMES_PER_ART_BATCH = 20
        // About 4 hours of doubling waits; after them a later scan or a manual action starts over
        const val MAX_RUN_ATTEMPTS = 9
    }

    private val artTracker = ArtDownloadTracker()
    private val notFounds = NotFoundHoldBack()
    private val libretroArtTracker = LibretroArtTracker()
    private var isRetroAchievementsStopped = false
    private var shouldRetry = false

    override suspend fun doWork(): Result = withContext(Dispatchers.IO) {
        val syncedHashes = mutableSetOf<String>()
        while (true) {
            // The scheduler checks this too, but a sync that version 2.0.0 queued can still run after the update
            if (settingsRepository.getCoverDownloadAnswer() != true) {
                return@withContext Result.success()
            }
            // Looked at again after each round, since a scan that ends during one schedules nothing
            val newRoms = getScannedRoms().filter { it.retroAchievementsHash.isNotBlank() && it.retroAchievementsHash !in syncedHashes }
            if (newRoms.isEmpty()) {
                break
            }
            val newHashes = newRoms.map { it.retroAchievementsHash }.distinct()

            if (keyStore.getApiKey() != null && !isRetroAchievementsStopped) {
                syncRetroAchievements(newHashes)
            }
            // Second, since it only fills the gaps, but whatever became of the first
            if (libretroSync.sync(libretroRomReader.matchableRoms(newRoms), libretroArtTracker)) {
                shouldRetry = true
            }
            syncedHashes += newHashes
        }

        // After a stop for good, another run would only ask RetroAchievements again
        val shouldRetryArt = artTracker.shouldRetry && !isRetroAchievementsStopped
        if (shouldRetry || shouldRetryArt || libretroArtTracker.shouldRetry) retryUnlessOutOfAttempts() else Result.success()
    }

    private suspend fun syncRetroAchievements(gameHashes: List<String>) {
        val libraryGameIds = retroAchievementsRepository.getGameIds(gameHashes).mapValues { it.value.id }
        val manualGameIds = gameMetadataDao.getManualMatches().associate { it.gameHash to it.gameId }
        val gameIds = RomMetadataSyncPlanner.resolveGameIds(gameHashes, libraryGameIds, manualGameIds)

        // First the art an earlier run left missing, which needs no API calls
        downloadMissingArt(gameIds, artTracker)

        // Read after that, since that can clear image paths, which storing these rows again later would otherwise bring back
        val existingRows = gameMetadataDao.getAllMetadata().associateBy { it.gameId }

        RomMetadataSyncPlanner.gamesToFetch(gameIds, existingRows).chunked(GAMES_PER_ART_BATCH).forEach { batch ->
            val stopDecision = fetchMetadata(batch, existingRows, notFounds)
            // Art downloads still run after a stop, since an API slowdown says nothing about the media host.
            downloadMissingArt(batch - notFounds.heldGameIds(), artTracker)

            if (stopDecision != null) {
                isRetroAchievementsStopped = true
                if (stopDecision is FetchDecision.StopAndRetryLater) shouldRetry = true
                return
            }
        }

        // Every game got its turn, so what's still held was never contradicted, and this few can really be missing from RetroAchievements
        notFounds.release().forEach { gameMetadataDao.upsertMetadata(it) }
    }

    private fun retryUnlessOutOfAttempts(): Result {
        return if (runAttemptCount + 1 < MAX_RUN_ATTEMPTS) Result.retry() else Result.success()
    }

    /** The ROMs as of the end of the scan in progress; asking starts the first scan if needed. */
    private suspend fun getScannedRoms(): List<Rom> {
        romsRepository.getRoms().first()
        romsRepository.getRomScanningStatus().first { it == RomScanningStatus.NOT_SCANNING }
        return romsRepository.getRoms().first()
    }

    private suspend fun fetchMetadata(gameIds: List<Long>, existingRows: Map<Long, RAGameMetadataEntity>, notFounds: NotFoundHoldBack): FetchDecision? {
        gameIds.forEach { gameId ->
            val previousRow = existingRows[gameId]
            val result = raWebApi.getGame(RAGameId(gameId))
            when (val decision = RomMetadataSyncPlanner.decideFetchResult(gameId, result, previousRow, System.currentTimeMillis())) {
                is FetchDecision.Store -> when (decision.row.fetchStatus) {
                    RAGameMetadataEntity.STATUS_NOT_FOUND -> {
                        if (notFounds.hold(decision.row)) {
                            // They could really be missing, which only an answer about a game that exists can tell
                            delay(DELAY_BETWEEN_API_CALLS_MS)
                            if (RomMetadataSyncPlanner.vouchesForApi(raWebApi.getControlGame())) {
                                notFounds.release().forEach { gameMetadataDao.upsertMetadata(it) }
                            } else {
                                notFounds.releaseAsFailed().forEach { gameMetadataDao.upsertMetadata(it) }
                                return FetchDecision.StopAndRetryLater()
                            }
                        }
                    }
                    RAGameMetadataEntity.STATUS_OK -> {
                        // A real answer shows the API is working, so the ones before it were real too
                        notFounds.release().forEach { gameMetadataDao.upsertMetadata(it) }
                        if (RomMetadataSyncPlanner.isArtOutdated(previousRow, decision.row)) {
                            artStore.deleteArt(gameId)
                        }
                        gameMetadataDao.upsertMetadata(decision.row)
                    }
                    else -> gameMetadataDao.upsertMetadata(decision.row)
                }
                is FetchDecision.StopAndRetryLater -> {
                    decision.failedRow?.let { gameMetadataDao.upsertMetadata(it) }
                    return decision
                }
                is FetchDecision.StopRun -> return decision
            }
            delay(DELAY_BETWEEN_API_CALLS_MS)
        }
        return null
    }

    private suspend fun downloadMissingArt(gameIds: List<Long>, tracker: ArtDownloadTracker) {
        if (!artStore.isAvailable() || tracker.isStopped) {
            return
        }

        val rows = gameMetadataDao.getAllMetadata().associateBy { it.gameId }
        val gamesMissingArt = RomMetadataSyncPlanner.artToDownload(gameIds, rows, artStore::exists).map { it.gameId }
        val semaphore = Semaphore(MAX_CONCURRENT_ART_DOWNLOADS)
        coroutineScope {
            // Shuffled so images that always fail, which stay on the list from one run to the next, don't line up and stop every run.
            gamesMissingArt.shuffled().map { gameId ->
                async {
                    semaphore.withPermit {
                        if (!tracker.isStopped) {
                            downloadArt(rows.getValue(gameId), tracker)
                        }
                    }
                }
            }.awaitAll()
        }
    }

    /** Gets the game's art, trying its images in order until one works. */
    private suspend fun downloadArt(firstRow: RAGameMetadataEntity, tracker: ArtDownloadTracker) {
        var row = firstRow
        while (true) {
            val art = RomMetadataSyncPlanner.chooseArt(row) ?: return
            if (artStore.exists(art.gameId, art.kind)) {
                return
            }

            val clearCount = artStore.clearCount
            val result = raWebApi.downloadImage(art.imagePath)
            val saveResult = result.getOrNull()?.let { artStore.save(art.gameId, art.kind, it, clearCount) }
            when (tracker.actionFor(RomMetadataSyncPlanner.decideArtOutcome(result.exceptionOrNull(), saveResult))) {
                ArtAction.DONE, ArtAction.STOP_DOWNLOADS -> return
                ArtAction.TRY_NEXT_KIND -> {
                    row = RomMetadataSyncPlanner.withoutImage(row, art.kind)
                    gameMetadataDao.upsertMetadata(row)
                }
            }
        }
    }
}
