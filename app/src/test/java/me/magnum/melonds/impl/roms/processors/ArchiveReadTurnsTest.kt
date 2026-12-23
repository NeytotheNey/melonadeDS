package me.magnum.melonds.impl.roms.processors

import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.concurrent.Callable
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.Future
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

class ArchiveReadTurnsTest {

    private val turns = ArchiveReadTurns()

    @Volatile
    private var cached: String? = null
    private val cacheLookups = AtomicInteger()

    private fun findCached(): String? {
        cacheLookups.incrementAndGet()
        return cached
    }

    private fun read(readArchive: () -> String) = turns.run(::findCached, { "cached $it" }, readArchive)

    /** Runs [block] while another thread extracts, which ends once [finishExtraction] is counted down. */
    private fun duringExtraction(extract: () -> String, block: (submit: (() -> String) -> Future<String>, finishExtraction: CountDownLatch) -> Unit) {
        val executor = Executors.newFixedThreadPool(2)
        val finishExtraction = CountDownLatch(1)
        try {
            val isExtracting = CountDownLatch(1)
            executor.submit {
                read {
                    isExtracting.countDown()
                    finishExtraction.await(10, TimeUnit.SECONDS)
                    extract()
                }
            }
            assertTrue(isExtracting.await(10, TimeUnit.SECONDS))
            block({ executor.submit(Callable(it)) }, finishExtraction)
        } finally {
            finishExtraction.countDown()
            executor.shutdownNow()
        }
    }

    /** Waits until the second reader has looked in the cache once and is on its way to the lock. */
    private fun awaitSecondReader() {
        val deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(10)
        while (cacheLookups.get() < 3 && System.nanoTime() < deadline) {
            Thread.sleep(1)
        }
        Thread.sleep(50)
    }

    @Test
    fun readAfterAnExtractionUsesTheExtractedFile() {
        duringExtraction(extract = { "extracted".also { cached = "rom" } }) { submit, finishExtraction ->
            val header = submit { read { "header from the archive" } }
            awaitSecondReader()
            assertEquals(false, header.isDone)

            finishExtraction.countDown()

            assertEquals("cached rom", header.get(10, TimeUnit.SECONDS))
        }
    }

    @Test
    fun readAfterAnExtractionThatLeftNothingReadsTheArchive() {
        duringExtraction(extract = { "cancelled" }) { submit, finishExtraction ->
            val header = submit { read { "header from the archive" } }
            awaitSecondReader()
            assertEquals(false, header.isDone)

            finishExtraction.countDown()

            assertEquals("header from the archive", header.get(10, TimeUnit.SECONDS))
        }
    }

    @Test
    fun cachedRomDoesNotWaitForAnExtraction() {
        duringExtraction(extract = { "extracted" }) { submit, _ ->
            cached = "other rom"

            assertEquals("cached other rom", submit { read { "header from the archive" } }.get(10, TimeUnit.SECONDS))
        }
    }

    @Test
    fun failedReadGivesUpItsTurn() {
        assertThrows(IllegalStateException::class.java) { read { error("not an archive") } }

        val executor = Executors.newSingleThreadExecutor()
        try {
            assertEquals("read", executor.submit(Callable { read { "read" } }).get(10, TimeUnit.SECONDS))
        } finally {
            executor.shutdownNow()
        }
    }
}
