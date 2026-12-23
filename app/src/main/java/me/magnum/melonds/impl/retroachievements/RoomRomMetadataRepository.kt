package me.magnum.melonds.impl.retroachievements

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.catch
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.conflate
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.onStart
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.transform
import kotlinx.coroutines.withContext
import me.magnum.melonds.common.suspendRunCatching
import me.magnum.melonds.database.daos.LibretroGameDao
import me.magnum.melonds.database.daos.RAGameMetadataDao
import me.magnum.melonds.database.entities.retroachievements.RAManualMatchEntity
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.domain.repositories.RomMetadataRepository
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.libretro.LibretroArtStore
import me.magnum.rcheevosapi.model.RAGameListEntry

class RoomRomMetadataRepository(
    private val gameMetadataDao: RAGameMetadataDao,
    private val libretroGameDao: LibretroGameDao,
    private val artStore: RetroAchievementsArtStore,
    private val libretroArtStore: LibretroArtStore,
    private val romsRepository: RomsRepository,
    settingsRepository: SettingsRepository,
    scope: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.IO),
) : RomMetadataRepository {

    private companion object {
        // A sync writes a row every second or so, which a debounce shorter than that would never settle on
        const val MIN_MS_BETWEEN_REBUILDS = 1000L
        const val MAX_HASHES_PER_QUERY = 500
    }

    // Playing a game changes the ROM list but not its hashes, and the first scan can take long, so the metadata shouldn't wait for it.
    private val romHashes: Flow<Set<String>> = romsRepository.getRoms()
        .map { roms -> roms.mapNotNull { rom -> rom.retroAchievementsHash.takeIf { it.isNotBlank() } }.toSet() }
        .distinctUntilChanged()
        .onStart { emit(emptySet()) }

    private val storageChanges: Flow<Unit> = combine(
        gameMetadataDao.observeSourceTables(),
        libretroGameDao.observeTable(),
        artStore.version,
        libretroArtStore.version,
    ) { _, _, _, _ -> }

    override val romMetadata: StateFlow<RomMetadataSnapshot> = combine(
        storageChanges,
        romHashes,
        settingsRepository.observeLibretroMetadataEnabled(),
    ) { _, hashes, isLibretroEnabled -> hashes to isLibretroEnabled }
        .mapThrottled(MIN_MS_BETWEEN_REBUILDS) { (hashes, isLibretroEnabled) ->
            // Tiles can always fall back on the banner, so a database problem isn't worth more than keeping what's there
            suspendRunCatching { loadSnapshot(hashes, isLibretroEnabled) }.getOrNull()
        }
        .filterNotNull()
        .catch { }
        .stateIn(scope, SharingStarted.WhileSubscribed(), RomMetadataSnapshot.EMPTY)

    override suspend fun markMetadataForRefresh() {
        val cutoff = RomMetadataSyncPlanner.refreshCutoff(System.currentTimeMillis())
        gameMetadataDao.markForRefetch(cutoff)
        libretroGameDao.markForRefresh(cutoff)
    }

    override fun clearDownloadedArt() {
        artStore.clear()
        libretroArtStore.clear()
    }

    override suspend fun setManualMatch(romHash: String, game: RAGameListEntry) {
        withContext(Dispatchers.IO) {
            val gameLeftUnshown = findGameLeftUnshown(romHash, game.gameId)
            gameMetadataDao.upsertManualMatch(RAManualMatchEntity(romHash, game.gameId, game.title))
            gameLeftUnshown?.let(artStore::deleteArt)
        }
    }

    override suspend fun removeManualMatch(romHash: String) {
        withContext(Dispatchers.IO) {
            gameMetadataDao.getManualMatch(romHash) ?: return@withContext
            val gameLeftUnshown = findGameLeftUnshown(romHash, null)
            gameMetadataDao.deleteManualMatch(romHash)
            gameLeftUnshown?.let(artStore::deleteArt)
        }
    }

    private suspend fun findGameLeftUnshown(romHash: String, newGameId: Long?): Long? {
        val romHashes = (romsRepository.getRoms().first().map { it.retroAchievementsHash } + romHash).filter { it.isNotBlank() }.distinct()
        val libraryGameIds = romHashes.chunked(MAX_HASHES_PER_QUERY).flatMap { gameMetadataDao.getLibraryEntries(it) }.associate { it.gameHash to it.gameId }
        val manualGameIds = gameMetadataDao.getManualMatches().associate { it.gameHash to it.gameId }
        return RomMetadataSyncPlanner.gameLeftUnshown(romHash, newGameId, romHashes, libraryGameIds, manualGameIds)
    }

    private suspend fun loadSnapshot(romHashes: Set<String>, isLibretroEnabled: Boolean): RomMetadataSnapshot {
        val gameHashes = gameMetadataDao.getHashesOfKnownGames()
        val manualMatches = gameMetadataDao.getManualMatches()
        val libretroGames = if (isLibretroEnabled) libretroGameDao.getAll() else emptyList()
        val gameIds = gameHashes.map { it.gameId } + manualMatches.map { it.gameId }
        return buildRomMetadataSnapshot(
            gameHashes = gameHashes,
            games = gameMetadataDao.getGamesWithoutRichPresence(),
            gameMetadata = gameMetadataDao.getAllMetadata(),
            achievementCounts = gameMetadataDao.getAchievementCounts().associateBy { it.gameId },
            art = artStore.findArt(gameIds),
            unmatchedRomHashes = findUnmatchedRomHashes(romHashes),
            manualMatches = manualMatches,
            manualMatchLibraryEntries = gameMetadataDao.getLibraryEntriesOfManualMatches(),
            libretroGames = libretroGames,
            libretroArt = libretroArtStore.findArt(libretroGames.mapNotNull { it.name }),
        )
    }

    private suspend fun findUnmatchedRomHashes(romHashes: Set<String>): Set<String> {
        if (romHashes.isEmpty() || !gameMetadataDao.hasHashLibrary()) {
            return emptySet()
        }
        val matched = romHashes.chunked(MAX_HASHES_PER_QUERY).flatMap { gameMetadataDao.findHashesInLibrary(it) }
        return romHashes - matched.toSet()
    }
}

/** Passes the first value now, then at most one per [intervalMs], ending on the latest; unlike a debounce, it keeps going. */
internal fun <T, R> Flow<T>.mapThrottled(intervalMs: Long, transform: suspend (T) -> R): Flow<R> {
    return conflate().transform { value ->
        emit(transform(value))
        delay(intervalMs)
    }
}
