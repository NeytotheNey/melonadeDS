package me.magnum.melonds.impl.libretro

import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withPermit
import me.magnum.melonds.database.daos.LibretroGameDao
import me.magnum.melonds.database.daos.RAGameMetadataDao
import me.magnum.melonds.database.entities.libretro.LibretroGameEntity
import me.magnum.melonds.impl.image.ArtFileStore.SaveResult
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtKind
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtStore

/** Fills the gaps that RetroAchievements leaves: matches each ROM once in libretro's database, then gets the art of those with no box art. */
class LibretroSync(
    private val libretroGameDao: LibretroGameDao,
    private val gameMetadataDao: RAGameMetadataDao,
    private val datCache: LibretroDatCache,
    private val artStore: LibretroArtStore,
    private val retroAchievementsArtStore: RetroAchievementsArtStore,
    private val downloadImage: suspend (name: String, kind: LibretroArtKind) -> LibretroImageResult,
) {

    private companion object {
        const val MAX_CONCURRENT_ART_DOWNLOADS = 2
        const val ROMS_PER_MATCH_BATCH = 20
        const val MAX_HASHES_PER_QUERY = 500
    }

    private class UnmatchedRom(val rom: LibretroRom, val previous: LibretroGameEntity?)

    /** Matches [roms] and downloads their art, storing as it goes; returns true when a DAT couldn't be had, so some have to wait for another run. */
    suspend fun sync(roms: List<LibretroRom>, tracker: LibretroArtTracker): Boolean {
        // The user picked another game for these, which this database knows nothing about
        val manualMatches = gameMetadataDao.getManualMatches().mapTo(HashSet()) { it.gameHash }
        val romsByHash = roms.filter { it.hash !in manualMatches }.groupBy { it.hash }
        val knownGames = libretroGameDao.getAll().associateBy { it.romHash }
        val dueRoms = romsByHash.filterKeys { (knownGames[it]?.matchedAt ?: LibretroGameEntity.MATCH_DUE) == LibretroGameEntity.MATCH_DUE }

        val dats = if (dueRoms.isEmpty()) null else datCache.load()
        val unmatchedRoms = if (dats == null) emptyList() else matchByGameCode(dueRoms.values, knownGames, dats)
        downloadArt(romsByHash.keys, tracker)

        // Last and one by one, since each reads a whole ROM
        if (dats != null) {
            unmatchedRoms.forEach { unmatched ->
                if (matchByCrc32(unmatched, dats)) {
                    downloadArt(setOf(unmatched.rom.hash), tracker)
                }
            }
        }
        return dueRoms.isNotEmpty() && dats?.details == null
    }

    /** Stores the ROMs whose game code and name find a game, and returns the others; ROMs that can't be read are in neither. */
    private suspend fun matchByGameCode(roms: Collection<List<LibretroRom>>, knownGames: Map<String, LibretroGameEntity>, dats: LibretroDats): List<UnmatchedRom> {
        val unmatchedRoms = mutableListOf<UnmatchedRom>()
        roms.chunked(ROMS_PER_MATCH_BATCH).forEach { batch ->
            val matches = batch.mapNotNull { copies ->
                val previous = knownGames[copies.first().hash]
                var readableRom: LibretroRom? = null
                val game = copies.firstNotNullOfOrNull { rom ->
                    currentCoroutineContext().ensureActive()
                    val gameCode = rom.readGameCode() ?: return@firstNotNullOfOrNull null
                    readableRom = readableRom ?: rom
                    dats.noIntro.findByGameCode(gameCode, rom.fileStem, rom.bannerTitle)
                }
                if (game == null) {
                    readableRom?.let { unmatchedRoms += UnmatchedRom(it, previous) }
                }
                game?.let { matchedGame(copies.first().hash, it, dats, previous, previous?.crc32) }
            }
            libretroGameDao.upsert(matches)
        }
        return unmatchedRoms
    }

    /** Matches a ROM by its whole content, and remembers when that finds nothing; returns whether it found a game. */
    private suspend fun matchByCrc32(unmatched: UnmatchedRom, dats: LibretroDats): Boolean {
        val context = currentCoroutineContext()
        val crc32 = unmatched.previous?.crc32 ?: unmatched.rom.readCrc32 { context.ensureActive() } ?: return false
        val game = dats.noIntro.findByCrc32(crc32)
        val row = if (game != null) {
            matchedGame(unmatched.rom.hash, game, dats, unmatched.previous, crc32)
        } else {
            LibretroGameEntity(unmatched.rom.hash, name = null, crc32 = crc32, matchedAt = System.currentTimeMillis())
        }
        libretroGameDao.upsert(listOf(row))
        return game != null
    }

    private fun matchedGame(romHash: String, game: DatGame, dats: LibretroDats, previous: LibretroGameEntity?, crc32: String?): LibretroGameEntity {
        val sameGame = previous?.takeIf { it.name == game.name }
        val details = if (dats.details != null) {
            dats.details.find(game)
        } else {
            sameGame?.run { LibretroDetails(developer, publisher, genre, description, released, releasedGranularity) }
        }
        return LibretroGameEntity(
            romHash = romHash,
            name = game.name,
            developer = details?.developer,
            publisher = details?.publisher,
            genre = details?.genre,
            released = details?.released,
            releasedGranularity = details?.releasedGranularity,
            description = details?.description,
            crc32 = crc32,
            // Without the details the art can still come, and the next run matches the ROM again
            matchedAt = if (dats.details != null) System.currentTimeMillis() else LibretroGameEntity.MATCH_DUE,
            boxArtMissingAt = sameGame?.boxArtMissingAt,
            titleMissingAt = sameGame?.titleMissingAt,
        )
    }

    private suspend fun downloadArt(romHashes: Set<String>, tracker: LibretroArtTracker) {
        if (!artStore.isAvailable() || tracker.isStopped) {
            return
        }

        val games = libretroGameDao.getAll().filter { it.romHash in romHashes }
        val downloads = libretroArtToDownload(games, findRetroAchievementsArt(games.map { it.romHash }), artStore::exists)
        // Shuffled so images that always fail don't line up and stop every run
        val failedDownloads = downloadAll(downloads.shuffled(), tracker)
        // One more try for a passing hiccup, as another run is at least 15 minutes away; a stop holds here too
        downloadAll(failedDownloads, tracker)
    }

    /** Returns what is left of the downloads that failed. */
    private suspend fun downloadAll(downloads: List<LibretroArtDownload>, tracker: LibretroArtTracker): List<LibretroArtDownload> = coroutineScope {
        val semaphore = Semaphore(MAX_CONCURRENT_ART_DOWNLOADS)
        downloads.map { download ->
            async {
                semaphore.withPermit { downloadFirstImage(download, tracker) }
            }
        }.awaitAll().filterNotNull()
    }

    private suspend fun findRetroAchievementsArt(romHashes: List<String>): Map<String, RetroAchievementsArtKind> {
        val gameIds = romHashes.chunked(MAX_HASHES_PER_QUERY).flatMap { gameMetadataDao.getLibraryEntries(it) }.associate { it.gameHash to it.gameId }
        val art = retroAchievementsArtStore.findArt(gameIds.values)
        return gameIds.mapNotNull { (romHash, gameId) -> art[gameId]?.let { romHash to it.kind } }.toMap()
    }

    /** Goes on to the next image only when the host says that there is none; returns the images still to ask for if one failed. */
    private suspend fun downloadFirstImage(download: LibretroArtDownload, tracker: LibretroArtTracker): LibretroArtDownload? {
        download.kinds.forEachIndexed { index, kind ->
            if (tracker.isStopped) {
                return null
            }
            val outcome = downloadImage(download.name, kind, artStore.clearCount)
            tracker.record(LibretroArtTracker.Image(download.name, kind), outcome).forEach { rememberMissing(it) }
            when (outcome) {
                LibretroArtTracker.Outcome.MISSING -> {}
                LibretroArtTracker.Outcome.FAILED -> return download.copy(kinds = download.kinds.drop(index))
                else -> return null
            }
        }
        return null
    }

    private suspend fun downloadImage(name: String, kind: LibretroArtKind, clearCount: Int): LibretroArtTracker.Outcome {
        return when (val result = downloadImage.invoke(name, kind)) {
            is LibretroImageResult.Image -> when (artStore.save(name, kind, result.bytes, clearCount)) {
                SaveResult.SAVED -> LibretroArtTracker.Outcome.SAVED
                SaveResult.NOT_AN_IMAGE -> LibretroArtTracker.Outcome.FAILED
                SaveResult.DISCARDED -> LibretroArtTracker.Outcome.DISCARDED
                SaveResult.FAILED -> LibretroArtTracker.Outcome.SAVE_FAILED
            }
            LibretroImageResult.NotFound -> LibretroArtTracker.Outcome.MISSING
            LibretroImageResult.RateLimited -> LibretroArtTracker.Outcome.RATE_LIMITED
            LibretroImageResult.Failed -> LibretroArtTracker.Outcome.FAILED
        }
    }

    private suspend fun rememberMissing(image: LibretroArtTracker.Image) {
        val now = System.currentTimeMillis()
        when (image.kind) {
            LibretroArtKind.BOX_ART -> libretroGameDao.markBoxArtMissing(image.name, now)
            LibretroArtKind.TITLE -> libretroGameDao.markTitleMissing(image.name, now)
        }
    }
}
