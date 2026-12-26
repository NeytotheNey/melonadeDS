package me.magnum.melonds.impl.emulator

import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import me.magnum.melonds.impl.diagnostics.DebugLog
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.nio.channels.FileChannel
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.nio.file.StandardOpenOption
import java.security.MessageDigest

/** The files behind the saves' paths, which are content URIs. */
interface SaveFiles {
    /** The same for every path that leads to the same file. */
    fun getKey(path: String): String

    /** Null when the file is missing or can't be read. */
    fun read(path: String): ByteArray?

    /** Empties the file and writes [data], on the disk when this returns true. */
    fun write(path: String, data: ByteArray): Boolean

    /** Writes [data] over a file of the same size without emptying it first, on the disk when this returns true. */
    fun overwrite(path: String, data: ByteArray): Boolean
}

/**
 * Writes the saves so that a kill, a power cut or a full disk can't leave an empty or a cut one. A content URI has no rename that replaces a file, so
 * the new save first goes to a journal in [journalDir], and [settle] ends a write that was cut off; the rules are in docs/code-notes.md, "Android save writes".
 */
class SaveFileWriter(
    private val journalDir: File,
    private val files: SaveFiles,
    private val warn: (message: String, cause: Exception?) -> Unit = { message, cause -> DebugLog.warn(DebugLog.TAG, message, cause) },
) {

    private val failedPaths = mutableSetOf<String>()

    private val _writeFailures = MutableSharedFlow<Unit>(extraBufferCapacity = 1)
    /** Once when a save can't be written, and again only after it was written in between. */
    val writeFailures: Flow<Unit> = _writeFailures

    /** Replaces the save at [path], a content URI or an absolute path; false when it isn't written, and then the caller tries again. */
    @Synchronized
    fun write(path: String, data: ByteArray): Boolean {
        val isWritten = if (path.startsWith('/')) replaceFile(File(path), data) else writeWithJournal(path, data)
        if (isWritten) {
            failedPaths.remove(path)
        } else if (failedPaths.add(path)) {
            _writeFailures.tryEmit(Unit)
        }
        return isWritten
    }

    private fun writeWithJournal(path: String, data: ByteArray): Boolean {
        val old = files.read(path)
        val journalFile = getJournalFile(path)
        val isWritten = if (replaceFile(journalFile, SaveJournal.create(data, old).toBytes())) {
            files.write(path, data)
        } else {
            // The internal storage is full. A file of the same size needs no new space, so it isn't emptied; one that would grow keeps its save.
            when (old?.size) {
                data.size -> files.overwrite(path, data)
                0 -> files.write(path, data)
                else -> false
            }
        }
        if (isWritten) {
            journalFile.delete()
        }
        return isWritten
    }

    /**
     * Ends a write of the save at [path] that was cut off, before anything reads the save. [keepCopy] puts a save that loses against the other one where
     * the player finds it; false makes this class keep it. False when the save isn't safe to use, and then nothing is lost yet.
     */
    @Synchronized
    fun settle(path: String, keepCopy: (ByteArray) -> Boolean): Boolean {
        // A new game with this save says it again when it can't be written
        failedPaths.remove(path)
        val journalFile = getJournalFile(path)
        if (!journalFile.exists()) {
            return true
        }
        val journal = readFile(journalFile)?.let { SaveJournal.fromBytes(it) }
        val current = files.read(path)
        if (journal == null || current == null) {
            warn("An unfinished save write can't be settled: journal ${journal != null}, save ${current != null}", null)
            // A damaged journal has nothing to give, the next write replaces it
            return journal == null
        }

        val state = journal.compare(current)
        warn("The last write of a save didn't end, its file is $state", null)
        val isSettled = when (state) {
            SaveJournal.FileState.WRITTEN -> true
            SaveJournal.FileState.TORN -> files.write(path, journal.data)
            SaveJournal.FileState.OLD, SaveJournal.FileState.PATCHY -> keep(path, current, keepCopy) && files.write(path, journal.data)
            SaveJournal.FileState.REPLACED -> keep(path, journal.data, keepCopy)
        }
        if (isSettled) {
            journalFile.delete()
        }
        return isSettled
    }

    private fun keep(path: String, data: ByteArray, keepCopy: (ByteArray) -> Boolean): Boolean {
        return keepCopy(data) || replaceFile(File(journalDir, "${getFileName(path)}.kept"), data)
    }

    private fun getJournalFile(path: String) = File(journalDir, "${getFileName(path)}.journal")

    private fun getFileName(path: String): String {
        return MessageDigest.getInstance("SHA-256").digest(files.getKey(path).toByteArray()).joinToString("") { "%02x".format(it) }
    }

    private fun readFile(file: File): ByteArray? {
        return try {
            file.readBytes()
        } catch (e: IOException) {
            warn("Could not read $file", e)
            null
        }
    }

    /** Replaces an internal file in one step that survives a power cut. */
    private fun replaceFile(file: File, data: ByteArray): Boolean {
        val newFile = File(file.path + ".tmp")
        return try {
            val folder = checkNotNull(file.parentFile)
            folder.mkdirs()
            FileOutputStream(newFile).use {
                it.write(data)
                it.fd.sync()
            }
            Files.move(newFile.toPath(), file.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING)
            // The rename itself
            FileChannel.open(folder.toPath(), StandardOpenOption.READ).use { it.force(true) }
            true
        } catch (e: IOException) {
            warn("Could not write $file", e)
            newFile.delete()
            false
        }
    }
}
