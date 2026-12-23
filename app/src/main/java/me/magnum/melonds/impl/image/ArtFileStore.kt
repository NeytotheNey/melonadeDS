package me.magnum.melonds.impl.image

import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import java.io.File
import java.io.IOException

/** A folder of downloaded art, apart from Coil's LRU cache, which could evict it; each source has its own folder and file names. */
abstract class ArtFileStore(private val getRootDir: () -> File?) {

    enum class SaveResult {
        SAVED,
        NOT_AN_IMAGE,
        /** The art was cleared after the download started. */
        DISCARDED,
        FAILED,
    }

    private val _version = MutableStateFlow(0L)
    private val clearLock = Any()
    private val tempFiles = TempFiles()

    /** Changes whenever art is added or removed. */
    val version: StateFlow<Long> = _version.asStateFlow()

    /** Take this before starting a download and hand it to the save, so that a download still in flight during [clear] can't put art back. */
    @Volatile
    var clearCount = 0
        private set

    fun isAvailable(): Boolean = getRootDir() != null

    fun clear() {
        synchronized(clearLock) {
            clearCount++
            getRootDir()?.deleteRecursively()
        }
        _version.update { it + 1 }
    }

    protected fun fileFor(fileName: String): File? = getRootDir()?.let { File(it, fileName) }

    /** The names of all files, so that many games take one look through the folder. */
    protected fun listFileNames(): Set<String> = getRootDir()?.list()?.toSet().orEmpty()

    /** Stores [bytes] if they look like an image; the file appears only when complete, so a partial write isn't a download. */
    protected fun saveFile(fileName: String, bytes: ByteArray, expectedClearCount: Int): SaveResult {
        if (!looksLikeImage(bytes)) {
            return SaveResult.NOT_AN_IMAGE
        }

        val file = fileFor(fileName) ?: return SaveResult.FAILED
        var tempFile: File? = null
        return try {
            tempFile = tempFiles.create(file)
            tempFile.writeBytes(bytes)
            val result = synchronized(clearLock) {
                when {
                    clearCount != expectedClearCount -> SaveResult.DISCARDED
                    // A failed rename can only mean the old file is still there on some file systems
                    tempFile.renameTo(file) || (file.delete() && tempFile.renameTo(file)) -> SaveResult.SAVED
                    else -> SaveResult.FAILED
                }
            }
            if (result == SaveResult.SAVED) {
                _version.update { it + 1 }
            }
            result
        } catch (_: IOException) {
            SaveResult.FAILED
        } finally {
            tempFile?.delete()
        }
    }

    protected fun deleteFiles(fileNames: List<String>) {
        fileNames.forEach { fileFor(it)?.delete() }
        _version.update { it + 1 }
    }

    private fun looksLikeImage(bytes: ByteArray): Boolean {
        fun startsWith(vararg signature: Int, offset: Int = 0): Boolean {
            return bytes.size >= offset + signature.size && signature.indices.all { (bytes[offset + it].toInt() and 0xFF) == signature[it] }
        }

        val isPng = startsWith(0x89, 0x50, 0x4E, 0x47)
        val isJpeg = startsWith(0xFF, 0xD8, 0xFF)
        val isGif = startsWith(0x47, 0x49, 0x46, 0x38)
        val isWebp = startsWith(0x52, 0x49, 0x46, 0x46) && startsWith(0x57, 0x45, 0x42, 0x50, offset = 8)
        return isPng || isJpeg || isGif || isWebp
    }
}
