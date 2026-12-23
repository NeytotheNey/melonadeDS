package me.magnum.melonds.impl.libretro

import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.runBlocking
import me.magnum.melonds.database.daos.LibretroGameDao
import me.magnum.melonds.database.daos.RAGameMetadataDao
import me.magnum.melonds.database.entities.libretro.LibretroGameEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameHashEntity
import me.magnum.melonds.database.entities.retroachievements.RAManualMatchEntity
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtKind
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtStore
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.lang.reflect.Proxy

class LibretroSyncTest {

    @get:Rule
    val temporaryFolder = TemporaryFolder()

    private class FakeLibretroGameDao : LibretroGameDao {
        val rows = linkedMapOf<String, LibretroGameEntity>()

        override suspend fun getAll() = rows.values.toList()
        override suspend fun upsert(games: List<LibretroGameEntity>) = games.forEach { rows[it.romHash] = it }
        override suspend fun markBoxArtMissing(name: String, missingAt: Long) = update(name) { it.copy(boxArtMissingAt = missingAt) }
        override suspend fun markTitleMissing(name: String, missingAt: Long) = update(name) { it.copy(titleMissingAt = missingAt) }
        override suspend fun markForRefresh(triedBefore: Long) = Unit
        override fun observeTable(): Flow<Boolean> = flowOf(true)

        private fun update(name: String, change: (LibretroGameEntity) -> LibretroGameEntity) = rows.replaceAll { _, row -> if (row.name == name) change(row) else row }
    }

    private val png = byteArrayOf(0x89.toByte(), 0x50, 0x4E, 0x47, 0, 0)
    private val dao = FakeLibretroGameDao()
    private val artStore by lazy { LibretroArtStore { File(temporaryFolder.root, "libretro_art") } }
    private val retroAchievementsArtStore by lazy { RetroAchievementsArtStore { File(temporaryFolder.root, "ra_art") } }
    private val images = mutableMapOf<Pair<String, LibretroArtKind>, LibretroImageResult>()
    // What an image's first request gets instead
    private val hiccups = mutableMapOf<Pair<String, LibretroArtKind>, LibretroImageResult>()
    private val asked = mutableListOf<Pair<String, LibretroArtKind>>()
    private val unavailableDats = mutableSetOf<LibretroDatFile>()
    private var manualMatches = emptyList<RAManualMatchEntity>()
    private var libraryEntries = emptyList<RAGameHashEntity>()
    private var datDownloads = 0
    private var crcReads = 0

    private val gameMetadataDao = Proxy.newProxyInstance(javaClass.classLoader, arrayOf(RAGameMetadataDao::class.java)) { _, method, _ ->
        when (method.name) {
            "getManualMatches" -> manualMatches
            "getLibraryEntries" -> libraryEntries
            else -> error("Not expected: ${method.name}")
        }
    } as RAGameMetadataDao

    private val noIntro = """
        clrmamepro (
        )
        game (
        	name "Contra 4 (USA)"
        	serial "YCTE"
        	rom ( name "Contra 4 (USA).nds" size 1 crc AAAAAAAA serial "YCTE" )
        )
        game (
        	name "Personal Trainer - Walking (USA) (En,Fr,Es)"
        	serial "IMWE"
        	rom ( name "Personal Trainer - Walking (USA) (En,Fr,Es).nds" size 1 crc BBBBBBBB serial "IMWE" )
        )
    """.trimIndent()

    private val details = """
        clrmamepro (
        )
        game (
        	name "Contra 4 (USA)"
        	serial "YCTE"
        	developer "WayForward"
        	releaseyear 2007
        	description "Run and gun..."
        )
    """.trimIndent()

    private fun rom(hash: String, fileStem: String, gameCode: String?, crc32: String? = "00000000") =
        LibretroRom(hash, fileStem, bannerTitle = "", readGameCode = { gameCode }, readCrc32 = { crc32.also { crcReads++ } })

    private fun sync(vararg roms: LibretroRom, tracker: LibretroArtTracker = LibretroArtTracker()): Boolean = runBlocking {
        val datCache = LibretroDatCache({ File(temporaryFolder.root, "dats") }, minGames = 1, logWarning = { _, _ -> }) { dat, file ->
            datDownloads++
            file.writeText(if (dat == LibretroDatFile.NO_INTRO) noIntro else details)
            dat !in unavailableDats
        }
        LibretroSync(dao, gameMetadataDao, datCache, artStore, retroAchievementsArtStore) { name, kind ->
            asked += name to kind
            hiccups.remove(name to kind) ?: images[name to kind] ?: LibretroImageResult.NotFound
        }.sync(roms.toList(), tracker)
    }

    private val contra = "Contra 4 (USA)"

    @Test
    fun aMatchedGameGetsItsDetailsAndBoxArt() {
        images[contra to LibretroArtKind.BOX_ART] = LibretroImageResult.Image(png)

        assertFalse(sync(rom("a", "contra_4", "YCTE"), rom("b", "Contra 4 (USA)", "YCTE")))

        val row = dao.rows.getValue("a")
        assertEquals(contra, row.name)
        assertEquals("WayForward", row.developer)
        assertEquals("2007" to "year", row.released to row.releasedGranularity)
        assertEquals("Run and gun...", row.description)
        assertEquals(LibretroArtKind.BOX_ART, artStore.findArt(listOf(contra)).getValue(contra).kind)
        assertEquals(listOf(contra to LibretroArtKind.BOX_ART), asked)
        assertEquals(0, crcReads)
    }

    @Test
    fun nothingIsReadDownloadedOrAskedForTwice() {
        images[contra to LibretroArtKind.BOX_ART] = LibretroImageResult.Image(png)
        val roms = arrayOf(rom("a", "contra_4", "YCTE"), rom("b", "homebrew", "####"))
        sync(*roms)
        val (reads, downloads, requests) = Triple(crcReads, datDownloads, asked.size)

        sync(*roms)

        assertEquals(Triple(1, 2, 1), Triple(reads, downloads, requests))
        assertEquals(Triple(reads, downloads, requests), Triple(crcReads, datDownloads, asked.size))
    }

    @Test
    fun aRomWithAnotherGamesCodeIsMatchedByItsContentOrNotAtAll() {
        sync(rom("a", "Pokemon Black 2 (patched)", "IMWE"), rom("b", "walk", "IMWE", crc32 = "BBBBBBBB"))

        assertNull(dao.rows.getValue("a").name)
        assertEquals("00000000", dao.rows.getValue("a").crc32)
        assertNotEquals(LibretroGameEntity.MATCH_DUE, dao.rows.getValue("a").matchedAt)
        assertEquals("Personal Trainer - Walking (USA) (En,Fr,Es)", dao.rows.getValue("b").name)
        assertEquals(2, crcReads)
    }

    @Test
    fun aRefreshMatchesAgainWithoutReadingTheRom() {
        dao.rows["a"] = LibretroGameEntity("a", null, crc32 = "BBBBBBBB", matchedAt = LibretroGameEntity.MATCH_DUE)

        sync(rom("a", "walk", "IMWE"))

        assertEquals("Personal Trainer - Walking (USA) (En,Fr,Es)", dao.rows.getValue("a").name)
        assertEquals(0, crcReads)
    }

    @Test
    fun aRomThatCannotBeReadIsNotRemembered() {
        sync(rom("a", "contra_4", gameCode = null), rom("b", "homebrew", "####", crc32 = null))

        assertTrue(dao.rows.isEmpty())
    }

    @Test
    fun withoutTheNamesNoRomCountsAsUnmatched() {
        unavailableDats += LibretroDatFile.NO_INTRO

        assertTrue(sync(rom("a", "contra_4", "YCTE"), rom("b", "homebrew", "####")))
        assertTrue(dao.rows.isEmpty())
    }

    @Test
    fun withoutTheDetailsTheArtComesAndTheRomIsMatchedAgain() {
        unavailableDats += LibretroDatFile.DETAILS
        images[contra to LibretroArtKind.BOX_ART] = LibretroImageResult.Image(png)

        assertTrue(sync(rom("a", "contra_4", "YCTE")))
        assertEquals(LibretroGameEntity.MATCH_DUE, dao.rows.getValue("a").matchedAt)
        assertTrue(artStore.exists(contra, LibretroArtKind.BOX_ART))

        unavailableDats.clear()
        assertFalse(sync(rom("a", "contra_4", "YCTE")))
        assertEquals("WayForward", dao.rows.getValue("a").developer)
    }

    @Test
    fun aGameTheUserPickedByHandIsLeftAlone() {
        manualMatches = listOf(RAManualMatchEntity("a", 5, "Picked"))

        sync(rom("a", "contra_4", "YCTE"))

        assertTrue(dao.rows.isEmpty())
        assertTrue(asked.isEmpty())
    }

    @Test
    fun retroAchievementsBoxArtLeavesNothingToDownload() {
        libraryEntries = listOf(RAGameHashEntity("a", 7))
        retroAchievementsArtStore.save(7, RetroAchievementsArtKind.BOX_ART, png)

        sync(rom("a", "contra_4", "YCTE"))

        assertEquals(contra, dao.rows.getValue("a").name)
        assertTrue(asked.isEmpty())
    }

    @Test
    fun aGameWithoutBoxArtGetsItsTitleScreenAndTheMissingOneIsRemembered() {
        images[contra to LibretroArtKind.TITLE] = LibretroImageResult.Image(png)

        sync(rom("a", "contra_4", "YCTE"))

        assertEquals(LibretroArtKind.TITLE, artStore.findArt(listOf(contra)).getValue(contra).kind)
        assertTrue(dao.rows.getValue("a").boxArtMissingAt != null)
        assertNull(dao.rows.getValue("a").titleMissingAt)
    }

    @Test
    fun missingImagesAreNotRememberedWhenNothingWasSaved() {
        sync(rom("a", "contra_4", "YCTE"))

        assertEquals(LibretroArtKind.entries.map { contra to it }, asked)
        assertNull(dao.rows.getValue("a").boxArtMissingAt)
        assertNull(dao.rows.getValue("a").titleMissingAt)
    }

    @Test
    fun aFailedOrDamagedBoxArtDoesNotFallBackToTheTitleScreen() {
        images[contra to LibretroArtKind.BOX_ART] = LibretroImageResult.Image("<html>".toByteArray())
        sync(rom("a", "contra_4", "YCTE"))

        images[contra to LibretroArtKind.BOX_ART] = LibretroImageResult.Failed
        sync(rom("a", "contra_4", "YCTE"))

        // Each run tries twice
        assertEquals(List(4) { contra to LibretroArtKind.BOX_ART }, asked)
        assertTrue(artStore.findArt(listOf(contra)).isEmpty())
    }

    @Test
    fun aPassingFailureIsMadeUpForInTheSameRun() {
        val tracker = LibretroArtTracker()
        hiccups[contra to LibretroArtKind.BOX_ART] = LibretroImageResult.Failed
        images[contra to LibretroArtKind.BOX_ART] = LibretroImageResult.Image(png)

        sync(rom("a", "contra_4", "YCTE"), tracker = tracker)

        assertTrue(artStore.exists(contra, LibretroArtKind.BOX_ART))
        assertFalse(tracker.shouldRetry)
    }

    @Test
    fun theSecondTryDoesNotAskAgainForWhatIsMissing() {
        images[contra to LibretroArtKind.TITLE] = LibretroImageResult.Failed

        sync(rom("a", "contra_4", "YCTE"))

        assertEquals(listOf(LibretroArtKind.BOX_ART, LibretroArtKind.TITLE, LibretroArtKind.TITLE).map { contra to it }, asked)
    }

    @Test
    fun aLaterRunAsksOnlyForWhatFailed() {
        val walking = "Personal Trainer - Walking (USA) (En,Fr,Es)"
        val roms = arrayOf(rom("a", "contra_4", "YCTE"), rom("b", "Walking", "IMWE"))
        images[contra to LibretroArtKind.BOX_ART] = LibretroImageResult.Image(png)
        images[walking to LibretroArtKind.BOX_ART] = LibretroImageResult.Failed
        val tracker = LibretroArtTracker()
        sync(*roms, tracker = tracker)
        assertTrue(tracker.shouldRetry)
        asked.clear()

        sync(*roms)

        assertEquals(List(2) { walking to LibretroArtKind.BOX_ART }, asked)
    }

    @Test
    fun aRateLimitGetsNoSecondTry() {
        images[contra to LibretroArtKind.BOX_ART] = LibretroImageResult.RateLimited

        sync(rom("a", "contra_4", "YCTE"))

        assertEquals(1, asked.size)
    }
}
