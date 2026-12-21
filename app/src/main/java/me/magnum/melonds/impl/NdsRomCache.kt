package me.magnum.melonds.impl

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.onStart
import kotlinx.coroutines.flow.receiveAsFlow
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.SizeUnit
import me.magnum.melonds.domain.repositories.SettingsRepository
import java.io.File
import java.io.FileOutputStream
import java.util.*

class NdsRomCache(private val context: Context, private val settingsRepository: SettingsRepository) {
    companion object {
        private const val ROMS_CACHE_DIR = "extracted_roms"
        private const val TEMP_FILE_NAME = "temp"
    }

    private class CouldNotCreateRomCacheDirectoryException : Exception("Failed to create ROM cache directory")

    private val cacheModifiedSubject = Channel<Unit>(Channel.CONFLATED)

    fun getCacheSizeFlow(): Flow<SizeUnit> {
        return cacheModifiedSubject.receiveAsFlow()
            .onStart { emit(Unit) }
            .map { calculateCacheSize() }
    }

    fun clearCache(): Boolean {
        val romCacheDir = context.externalCacheDir?.let { File(it, ROMS_CACHE_DIR) } ?: return false
        val result = romCacheDir.deleteRecursively()
        cacheModifiedSubject.trySend(Unit)

        return result
    }

    fun getCachedRomFile(rom: Rom, forUse: Boolean = false): Uri? {
        val romHash = cacheFileName(rom)
        val romCacheDir = context.externalCacheDir?.let { File(it, ROMS_CACHE_DIR) }
        if (romCacheDir == null || !romCacheDir.isDirectory) {
            return null
        }

        val romFile = File(romCacheDir, romHash)
        return if (romFile.isFile) {
            if (forUse) {
                romFile.setLastModified(Date().time)
            }

            DocumentFile.fromFile(romFile).uri
        } else {
            null
        }
    }

    /** Caches the ROM's file; [romExtractor] copies the contents and returns false on failure, which deletes the cached file. */
    fun cacheRom(rom: Rom, romExtractor: RomExtractor) {
        val romCacheDir = context.externalCacheDir?.let { File(it, ROMS_CACHE_DIR) }
        if (romCacheDir == null || !(romCacheDir.isDirectory || romCacheDir.mkdirs())) {
            throw CouldNotCreateRomCacheDirectoryException()
        }

        val tempCachedFile = File(romCacheDir, TEMP_FILE_NAME)
        // Taken before the extraction, so the file is named for the archive that was read
        val romHash = cacheFileName(rom)

        try {
            val romFileSize = romExtractor.getExtractedRomFileSize()
            freeCacheSpaceIfRequired(romFileSize)

            tempCachedFile.outputStream().use {
                val success = romExtractor.saveRomFile(it)
                if (success) {
                    val cachedFile = File(romCacheDir, romHash)
                    tempCachedFile.renameTo(cachedFile)
                    cacheModifiedSubject.trySend(Unit)
                } else {
                    tempCachedFile.delete()
                }
            }
        } catch (e: Exception) {
            tempCachedFile.delete()
            throw e
        }
    }

    /** The cached file's name; the archive's size and last change are in it, so a replaced archive is extracted again. */
    private fun cacheFileName(rom: Rom): String {
        val archive = DocumentFile.fromSingleUri(context, rom.uri)
        return "${rom.uri.hashCode()}-${archive?.length() ?: 0}-${archive?.lastModified() ?: 0}"
    }

    private fun calculateCacheSize(): SizeUnit {
        val romCacheDir = context.externalCacheDir?.let { File(it, ROMS_CACHE_DIR) }
        val cacheSize = romCacheDir?.listFiles()?.sumOf { file: File -> file.length() } ?: 0L
        return SizeUnit.Bytes(cacheSize)
    }

    private fun freeCacheSpaceIfRequired(requiredSize: SizeUnit) {
        val currentCacheSize = calculateCacheSize()
        val maxCacheSize = settingsRepository.getRomCacheMaxSize()

        val requiredCacheSize = currentCacheSize + requiredSize
        if (requiredCacheSize > maxCacheSize) {
            freeCacheSpace(requiredCacheSize - maxCacheSize)
        }
    }

    private fun freeCacheSpace(sizeToFree: SizeUnit) {
        val romCacheDir = context.externalCacheDir?.let { File(it, ROMS_CACHE_DIR) }
        // Use the last modified timestamp to determine the last time the ROM was used. The timestamp must be updated whenever the ROM is requested for use
        val romFilesByCreationDate = romCacheDir?.listFiles()?.sortedBy { file: File -> file.lastModified() } ?: return
        var freedBytes = SizeUnit.Bytes(0)

        for (file in romFilesByCreationDate) {
            freedBytes += file.length()
            file.delete()

            if (freedBytes >= sizeToFree) {
                break
            }
        }
    }

    interface RomExtractor {
        /** Returns the uncompressed size of the ROM file to be extracted. */
        fun getExtractedRomFileSize(): SizeUnit

        /** Extracts the ROM into [FileOutputStream]; returns false on failure or interruption, which deletes the cached file. */
        fun saveRomFile(fileStream: FileOutputStream): Boolean
    }
}