package me.magnum.melonds.impl.libretro

import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.util.concurrent.TimeUnit

class LibretroDatCacheTest {

    @get:Rule
    val temporaryFolder = TemporaryFolder()

    private val dir by lazy { File(temporaryFolder.root, "libretro") }
    private val downloads = mutableListOf<LibretroDatFile>()
    private var body: String? = dat("New")

    private fun dat(name: String) = "clrmamepro (\n)\ngame (\n\tname \"$name (USA)\"\n\tserial \"AAAE\"\n)\n"

    private fun load() = runBlocking {
        LibretroDatCache({ dir }, minGames = 1, logWarning = { _, _ -> }) { dat, file ->
            downloads += dat
            body?.let { file.writeText(it) } != null
        }.load()
    }

    private fun LibretroDats?.name() = this?.noIntro?.let { index -> listOf("New", "Old").firstNotNullOfOrNull { index.findByGameCode("AAAE", "$it (USA)", "") } }?.name

    private fun cache(content: String, ageDays: Long) {
        dir.mkdirs()
        LibretroDatFile.entries.forEach {
            File(dir, it.cacheName).apply { writeText(content) }.setLastModified(System.currentTimeMillis() - TimeUnit.DAYS.toMillis(ageDays))
        }
    }

    @Test
    fun theFilesAreDownloadedOnceAndThenReused() {
        assertEquals("New (USA)", load().name())
        assertEquals("New (USA)", load().name())

        assertEquals(LibretroDatFile.entries, downloads)
        assertEquals(LibretroDatFile.entries.map { it.cacheName }.toSet(), dir.list()!!.toSet())
    }

    @Test
    fun filesOlderThanTwoWeeksAreDownloadedAgain() {
        cache(dat("Old"), ageDays = 13)
        assertEquals("Old (USA)", load().name())

        cache(dat("Old"), ageDays = 15)
        assertEquals("New (USA)", load().name())
    }

    @Test
    fun anOldFileStillServesWhenTheDownloadFails() {
        cache(dat("Old"), ageDays = 15)
        body = null

        assertEquals("Old (USA)", load().name())
    }

    @Test
    fun aCutOffDownloadIsNoDatAndIsNotKept() {
        body = dat("New").dropLast(3)

        assertNull(load())
        assertFalse(File(dir, LibretroDatFile.NO_INTRO.cacheName).exists())
    }

    @Test
    fun aDamagedCachedFileIsDownloadedAgain() {
        cache("clrmamepro (", ageDays = 1)

        assertEquals("New (USA)", load().name())
    }

    @Test
    fun aDownloadStillEndingDoesNotTouchTheNextOnes() = runBlocking {
        val hasStarted = CompletableDeferred<Unit>()
        val tempFiles = mutableListOf<File>()
        val cache = LibretroDatCache({ dir }, minGames = 1, logWarning = { _, _ -> }) { _, file ->
            tempFiles += file
            file.writeText(dat("New"))
            if (tempFiles.size == 1) {
                hasStarted.complete(Unit)
                awaitCancellation()
            }
            true
        }
        val replaced = launch { cache.load() }
        hasStarted.await()

        assertEquals("New (USA)", cache.load().name())
        assertTrue(tempFiles.first().exists())
        replaced.cancelAndJoin()

        assertEquals(3, tempFiles.distinct().size)
        assertEquals(LibretroDatFile.entries.map { it.cacheName }.toSet(), dir.list()!!.toSet())
    }

    @Test
    fun aKilledProcessLeavesNothingBehindForLong() {
        dir.mkdirs()
        File(dir, "no-intro.dat-123.tmp").writeText(dat("Old"))

        assertEquals("New (USA)", load().name())
        assertEquals(LibretroDatFile.entries.map { it.cacheName }.toSet(), dir.list()!!.toSet())
    }

    @Test
    fun theNamesAloneAreEnoughToMatch() = runBlocking {
        val dats = LibretroDatCache({ dir }, minGames = 1, logWarning = { _, _ -> }) { dat, file ->
            file.writeText(dat("New"))
            dat == LibretroDatFile.NO_INTRO
        }.load()

        assertNotNull(dats)
        assertNull(dats!!.details)
    }
}
