package me.magnum.melonds.impl.roms

import kotlinx.serialization.json.Json
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class GbaRomHashCacheTest {

    @get:Rule
    val temporaryFolder = TemporaryFolder()

    private val json = Json {
        ignoreUnknownKeys = true
        explicitNulls = false
    }
    private val file by lazy { File(temporaryFolder.root, "gba_rom_hashes.json") }
    private var computeCount = 0

    private val hashA = "605b89b67018abcea91e693a4dd25be3"
    private val hashB = "e26ee0d44e809351c8ce2d73c7400cdd"

    private fun cache() = GbaRomHashCache(json, file)

    private fun GbaRomHashCache.hash(uri: String = "content://rom.gba", size: Long = 100, lastModified: Long = 5, value: String = hashA): String {
        return getOrCompute(uri, size, lastModified) {
            computeCount++
            value
        }
    }

    @Test
    fun theSameSizeAndTimeUseTheKeptHash() {
        cache().hash()

        assertEquals(hashA, cache().hash(value = hashB))
        assertEquals(1, computeCount)
    }

    @Test
    fun aChangedSizeOrTimeComputesTheHashAgain() {
        val cache = cache()
        cache.hash()

        assertEquals(hashB, cache.hash(size = 101, value = hashB))
        assertEquals(hashA, cache.hash(size = 101, lastModified = 6, value = hashA))
        assertEquals(3, computeCount)
    }

    @Test
    fun anUnknownSizeOrTimeKeepsNothing() {
        val cache = cache()
        cache.hash(lastModified = 0)
        cache.hash(size = 0)

        assertEquals(hashB, cache.hash(lastModified = 0, value = hashB))
        assertEquals(hashB, cache().hash(size = 0, value = hashB))
        assertEquals(4, computeCount)
        assertEquals(false, file.exists())
    }

    @Test
    fun aBlankHashIsKeptToo() {
        cache().hash(value = "")

        assertEquals("", cache().hash())
        assertEquals(1, computeCount)
    }

    @Test
    fun aBrokenFileReadsAsEmpty() {
        file.writeText("not json")

        assertEquals(hashA, cache().hash())
        assertEquals(1, computeCount)
    }

    @Test
    fun aFileOverTheSizeLimitReadsAsEmpty() {
        cache().hash()
        file.appendText(" ".repeat(GbaRomHashCache.MAX_FILE_BYTES.toInt()))

        assertEquals(hashB, cache().hash(value = hashB))
        assertEquals(2, computeCount)
    }

    @Test
    fun anotherKindOfHashIsKeptByItsOwnForm() {
        fun crc32Cache() = GbaRomHashCache(json, file, Regex("[0-9A-F]{8}"))
        crc32Cache().hash(value = "DD88761C")

        assertEquals("DD88761C", crc32Cache().hash())
        // Not one of this kind
        assertEquals(hashA, cache().hash())
        assertEquals(2, computeCount)
    }

    @Test
    fun anEntryWithAHashOfTheWrongFormIsDropped() {
        file.writeText("""[{"uri": "content://rom.gba", "size": 100, "lastModified": 5, "hash": "not a hash"}]""")

        assertEquals(hashA, cache().hash())
        assertEquals(1, computeCount)
    }
}
