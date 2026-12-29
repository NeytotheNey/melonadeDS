package me.magnum.melonds.impl.emulator

import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.async
import kotlinx.coroutines.flow.take
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.yield
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeFalse
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class SaveFileWriterTest {

    private class Killed : RuntimeException()

    /** One save file whose write can be cut off after some bytes, as a kill or a full disk does. */
    private class FakeFiles(var content: ByteArray?) : SaveFiles {
        var killAfter: Int? = null
        var failAfter: Int? = null
        var overwrites = 0

        override fun getKey(path: String) = path.substringAfter("tree/")

        override fun read(path: String) = content

        override fun write(path: String, data: ByteArray): Boolean {
            killAfter?.let {
                if (it >= 0) content = data.copyOf(it)
                throw Killed()
            }
            failAfter?.let {
                content = data.copyOf(it)
                return false
            }
            content = data
            return true
        }

        override fun overwrite(path: String, data: ByteArray): Boolean {
            overwrites++
            content = data
            return true
        }
    }

    @get:Rule
    val folder = TemporaryFolder()

    private val oldSave = ByteArray(4096) { (it % 251 + 1).toByte() }
    private val newSave = ByteArray(4096) { (it % 241 + 3).toByte() }
    private val otherSave = ByteArray(4096) { (it % 239 + 7).toByte() }
    private val files = FakeFiles(oldSave)
    private val copies = mutableListOf<ByteArray>()
    private lateinit var journalDir: File
    private lateinit var writer: SaveFileWriter

    @Before
    fun setUp() {
        // The writer flushes the journal's folder, which Windows can't open
        assumeFalse(System.getProperty("os.name").orEmpty().startsWith("Windows"))
        journalDir = File(folder.root, "journals")
        writer = newWriter()
    }

    // As after a new start of the app
    private fun newWriter() = SaveFileWriter(journalDir, files) { _, _ -> }

    /** Writes [newSave] and is killed after [bytes] of it, before the file is touched if that's -1. */
    private fun writeAndKill(bytes: Int) {
        files.killAfter = bytes
        try {
            writer.write(PATH, newSave)
        } catch (_: Killed) {
        }
        files.killAfter = null
        writer = newWriter()
    }

    private fun settle(path: String = PATH, isCopyKept: Boolean = true) = writer.settle(path) {
        if (isCopyKept) copies.add(it)
        isCopyKept
    }

    private fun journalFiles() = journalDir.list().orEmpty().toList()

    private fun assertSave(expected: ByteArray) = assertArrayEquals(expected, files.content)

    @Test
    fun aWriteLeavesNoJournal() {
        assertTrue(writer.write(PATH, newSave))

        assertSave(newSave)
        assertEquals(emptyList<String>(), journalFiles())
        assertTrue(settle())
        assertSave(newSave)
    }

    @Test
    fun aCutSaveIsWrittenAgain() {
        for (bytes in listOf(0, 1, 512, 4000, 4095)) {
            files.content = oldSave
            writeAndKill(bytes)

            assertTrue(settle())

            assertSave(newSave)
            assertEquals(emptyList<String>(), journalFiles())
            assertEquals(0, copies.size)
        }
    }

    @Test
    fun aWriteKilledBeforeItTouchedTheFileIsDoneAndTheOldSaveIsKept() {
        writeAndKill(-1)
        assertSave(oldSave)

        assertTrue(settle())

        assertSave(newSave)
        assertArrayEquals(oldSave, copies.single())
    }

    @Test
    fun aWriteKilledRightBeforeItsEndChangesNothing() {
        writeAndKill(newSave.size)

        assertTrue(settle())

        assertSave(newSave)
        assertEquals(0, copies.size)
        assertEquals(emptyList<String>(), journalFiles())
    }

    @Test
    fun aSaveWithHolesIsWrittenAgainAndKept() {
        writeAndKill(0)
        val patchy = newSave.copyOf().also { it.fill(0, 1024, 2048) }
        files.content = patchy

        assertTrue(settle())

        assertSave(newSave)
        assertArrayEquals(patchy, copies.single())
    }

    @Test
    fun aSaveSomebodyPutThereWinsAndTheUnfinishedOneIsKept() {
        for (other in listOf(otherSave, otherSave.copyOf(100), newSave + otherSave)) {
            copies.clear()
            files.content = oldSave
            writeAndKill(100)
            files.content = other

            assertTrue(settle())

            assertSave(other)
            assertArrayEquals(newSave, copies.single())
            assertEquals(emptyList<String>(), journalFiles())
        }
    }

    @Test
    fun aCopyWithNoFolderStaysInTheAppsStorage() {
        writeAndKill(100)
        files.content = otherSave

        assertTrue(settle(isCopyKept = false))

        assertSave(otherSave)
        assertArrayEquals(newSave, File(journalDir, journalFiles().single { it.endsWith(".kept") }).readBytes())
    }

    @Test
    fun nothingChangesWhileNoCopyCanBeKept() {
        writeAndKill(100)
        files.content = otherSave
        val journal = File(journalDir, journalFiles().single())
        // The name for the copy is taken by a folder that isn't empty, so nothing can replace it
        File(journalDir, "${journal.nameWithoutExtension}.kept/x").mkdirs()

        assertFalse(settle(isCopyKept = false))

        assertSave(otherSave)
        assertTrue(journal.exists())
    }

    @Test
    fun aRepairThatFailsIsTriedAgainAtTheNextStart() {
        writeAndKill(100)
        files.failAfter = 10
        assertFalse(settle())

        files.failAfter = null
        assertTrue(settle())
        assertSave(newSave)
    }

    @Test
    fun aRepairThatIsKilledIsDoneAtTheNextStart() {
        writeAndKill(100)
        files.killAfter = 50
        try {
            settle()
        } catch (_: Killed) {
        }
        files.killAfter = null

        assertTrue(settle())
        assertSave(newSave)
    }

    @Test
    fun aSaveThatCannotBeReadIsLeftAlone() {
        writeAndKill(100)
        files.content = null

        assertFalse(settle())

        assertEquals(1, journalFiles().size)
    }

    @Test
    fun aFailedWriteIsRepairedAfterTheAppIsGone() {
        files.failAfter = 100
        assertFalse(writer.write(PATH, otherSave))
        assertFalse(writer.write(PATH, newSave))
        files.failAfter = null
        writer = newWriter()

        assertTrue(settle())

        assertSave(newSave)
    }

    @Test
    fun aSaveMadeWhileTheFileWasAwayIsWrittenOnceItIsBack() {
        for (back in listOf(oldSave, otherSave.copyOf(100))) {
            copies.clear()
            files.content = null
            files.killAfter = -1
            try {
                writer.write(PATH, newSave)
            } catch (_: Killed) {
            }
            files.killAfter = null
            files.content = back

            assertTrue(settle())

            assertSave(newSave)
            assertArrayEquals(back, copies.single())
        }
    }

    @Test
    fun aFailureIsToldOnceAndAgainInTheNextGame() = runBlocking {
        files.failAfter = 0
        val failures = async(start = CoroutineStart.UNDISPATCHED) { writer.writeFailures.take(2).toList() }
        writer.write(PATH, newSave)
        yield()
        writer.write(PATH, newSave)
        yield()
        assertFalse(failures.isCompleted)

        settle()
        writer.write(PATH, newSave)
        assertEquals(2, withTimeout(1000) { failures.await() }.size)
    }

    @Test
    fun aDamagedJournalIsNoSave() {
        writeAndKill(100)
        val journal = File(journalDir, journalFiles().single())
        val bytes = journal.readBytes()
        for (damaged in listOf(ByteArray(0), bytes.copyOf(bytes.size - 1), bytes.copyOf().also { it[200]++ })) {
            files.content = otherSave
            journal.writeBytes(damaged)

            assertTrue(settle())

            assertSave(otherSave)
        }
    }

    @Test
    fun aJournalIsOnlyForItsOwnFile() {
        writeAndKill(0)
        assertTrue(settle(path = "content://b/tree/other.sav"))
        assertSave(ByteArray(0))

        // The same file through another folder's access
        assertTrue(settle(path = "content://c/tree/game.sav"))
        assertSave(newSave)
    }

    @Test
    fun withNoRoomForAJournalOnlyASaveThatNeedsNoNewSpaceIsWritten() {
        // A file where the folder should be, so no journal can be made
        journalDir.writeBytes(ByteArray(1))

        assertTrue(writer.write(PATH, newSave))
        assertSave(newSave)
        assertEquals(1, files.overwrites)

        assertFalse(writer.write(PATH, newSave + otherSave))
        assertSave(newSave)

        files.content = ByteArray(0)
        assertTrue(writer.write(PATH, newSave))
        assertSave(newSave)
    }

    @Test
    fun anInternalFileIsReplaced() {
        val file = File(folder.root, "wfcsettings.bin").apply { writeBytes(oldSave) }

        assertTrue(writer.write(file.path, newSave))

        assertArrayEquals(newSave, file.readBytes())
        assertEquals(listOf("wfcsettings.bin"), folder.root.list().orEmpty().toList())
    }

    private companion object {
        const val PATH = "content://a/tree/game.sav"
    }
}
