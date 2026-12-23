package me.magnum.melonds.impl.roms.processors

import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.isActive
import me.magnum.melonds.impl.uridelegates.UriHandler
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.RomMetadata
import me.magnum.melonds.domain.model.SizeUnit
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.extensions.isBlank
import me.magnum.melonds.extensions.nameWithoutExtension
import me.magnum.melonds.impl.roms.GbaRomHashCache
import me.magnum.melonds.impl.roms.NdsRomCache
import me.magnum.melonds.impl.roms.GbaRomHash
import me.magnum.melonds.impl.roms.GbaRomHeader
import me.magnum.melonds.impl.roms.RomProcessor
import java.io.FileOutputStream
import java.io.FilterInputStream
import java.io.IOException
import java.io.InputStream
import kotlin.coroutines.Continuation
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException
import kotlin.coroutines.suspendCoroutine

abstract class CompressedRomFileProcessor(
    private val context: Context,
    private val uriHandler: UriHandler,
    private val ndsRomCache: NdsRomCache,
    private val gbaHashCache: GbaRomHashCache,
) : RomFileProcessor {

    private sealed class RomExtractionException(message: String) : Exception(message)
    private class CouldNotOpenCompressedFileException : RomExtractionException("Failed to open compressed file for extraction")
    private class CouldNotFindNdsRomException : RomExtractionException("Failed to find an NDS ROM to extract")
    private class CouldNotFindExtractedFileException : RomExtractionException("Failed to find extracted NDS ROM file")

    private val archiveReadTurns = ArchiveReadTurns()

    private companion object {
        val ROM_EXTENSION_SYSTEMS = mapOf("nds" to RomSystem.DS, "dsi" to RomSystem.DS, "ids" to RomSystem.DS, "gba" to RomSystem.GBA)
    }

    override fun getRomFromUri(romUri: Uri, parentUri: Uri?): Rom? {
        return try {
            context.contentResolver.openInputStream(romUri)?.use { stream ->
                getNdsEntryStreamInFileStream(stream)?.use { romFileStream ->
                    val romDocument = uriHandler.getUriDocument(romUri)
                    getRomMetadataInZipEntry(romFileStream, romUri, romDocument)?.let { romMetadata ->
                        val isDsiWareTitle = romFileStream.system == RomSystem.DS && romMetadata.isDSiWareTitle
                        val fileTitle = romDocument?.nameWithoutExtension
                        val romName = when (romFileStream.system) {
                            RomSystem.DS -> romMetadata.romTitle.takeUnless { it.isBlank() } ?: fileTitle ?: ""
                            // Same as GbaRomFileProcessor: the file name says more than the 12-character header title
                            RomSystem.GBA -> fileTitle?.takeUnless { it.isBlank() } ?: romMetadata.romTitle
                        }
                        Rom(
                            name = romName,
                            developerName = romMetadata.developerName,
                            fileName = romDocument?.name ?: "",
                            uri = romUri,
                            parentTreeUri = parentUri,
                            config = if (isDsiWareTitle) RomConfig.forDsiWareTitle() else RomConfig.default(),
                            lastPlayed = null,
                            isDsiWareTitle = isDsiWareTitle,
                            retroAchievementsHash = romMetadata.retroAchievementsHash,
                            system = romFileStream.system,
                        )
                    }
                }
            }
        } catch (e: Exception) {
            e.printStackTrace()
            null
        }
    }

    override fun getRomIcon(rom: Rom): Bitmap? {
        if (rom.system == RomSystem.GBA) {
            return null
        }
        return try {
            getBestRomInputStream(rom)?.use {
                RomProcessor.getRomIcon(it)
            }
        } catch (e: Exception) {
            e.printStackTrace()
            null
        }
    }

    override fun getRomInfo(rom: Rom): RomInfo? {
        return try {
            archiveReadTurns.run(
                findCached = { ndsRomCache.getCachedRomFile(rom) },
                useCached = { cachedRomUri -> context.contentResolver.openInputStream(cachedRomUri)?.use { readRomInfo(rom, it) } },
                readArchive = { openRomInArchive(rom)?.use { readRomInfo(rom, it) } },
            )
        } catch (e: Exception) {
            e.printStackTrace()
            null
        }
    }

    override fun <T : Any> readRom(rom: Rom, read: (InputStream) -> T): T? {
        return archiveReadTurns.run(
            findCached = { ndsRomCache.getCachedRomFile(rom) },
            useCached = { cachedRomUri -> context.contentResolver.openInputStream(cachedRomUri)?.use(read) },
            readArchive = { openRomInArchive(rom)?.use(read) },
        )
    }

    private fun readRomInfo(rom: Rom, inputStream: InputStream): RomInfo? {
        return when (rom.system) {
            RomSystem.DS -> RomProcessor.getRomInfo(rom, inputStream)
            RomSystem.GBA -> GbaRomHeader.getRomInfo(rom, inputStream)
        }
    }

    override suspend fun getRealRomUri(rom: Rom): Uri? {
        return try {
            suspendCoroutine { continuation ->
                archiveReadTurns.run(
                    findCached = { ndsRomCache.getCachedRomFile(rom, true) },
                    useCached = { cachedRomUri -> continuation.resume(cachedRomUri) },
                    readArchive = { extractRomFile(rom, continuation) },
                )
            }
        } catch (_: RomExtractionException) {
            null
        }
    }

    /** The system of the ROM file named [fileName] in an archive, or null if it isn't a ROM the app runs. */
    protected fun getRomFileSystem(fileName: String): RomSystem? {
        return ROM_EXTENSION_SYSTEMS[fileName.substringAfterLast('.').lowercase()]
    }

    private fun getBestRomInputStream(rom: Rom): InputStream? {
        val cachedRomUri = ndsRomCache.getCachedRomFile(rom)
        return if (cachedRomUri != null) {
            context.contentResolver.openInputStream(cachedRomUri)
        } else {
            openRomInArchive(rom)
        }
    }

    private fun openRomInArchive(rom: Rom): InputStream? {
        return context.contentResolver.openInputStream(rom.uri)?.let {
            getNdsEntryStreamInFileStream(it)
        }
    }

    private fun getRomMetadataInZipEntry(romFileStream: RomFileStream, archiveUri: Uri, archiveDocument: DocumentFile?): RomMetadata? {
        return when (romFileStream.system) {
            RomSystem.DS -> RomProcessor.getRomMetadata(romFileStream)
            // Keyed by the archive, whose size and last change cover the entry
            RomSystem.GBA -> GbaRomHeader.getRomMetadata(romFileStream) { rom -> gbaHashCache.getOrCompute(archiveUri, archiveDocument) { GbaRomHash.compute(rom) } }
        }
    }

    private fun extractRomFile(rom: Rom, continuation: Continuation<Uri>) {
        context.contentResolver.openInputStream(rom.uri)?.use {
            getNdsEntryStreamInFileStream(it)?.use { romFileStream ->
                ndsRomCache.cacheRom(rom, object : NdsRomCache.RomExtractor {
                    override fun getExtractedRomFileSize(): SizeUnit {
                        return romFileStream.romFileSize
                    }

                    override fun saveRomFile(fileStream: FileOutputStream): Boolean {
                        val buffer = ByteArray(8192)

                        try {
                            do {
                                val read = romFileStream.read(buffer)
                                if (read <= 0) {
                                    break
                                }

                                fileStream.write(buffer, 0, read)
                            } while (continuation.context.isActive)
                        } catch (_: IOException) {
                            return false
                        }

                        return continuation.context.isActive
                    }
                })

                if (continuation.context.isActive) {
                    val cachedRomUri = ndsRomCache.getCachedRomFile(rom)
                    if (cachedRomUri == null) {
                        continuation.resumeWithException(CouldNotFindExtractedFileException())
                    } else {
                        continuation.resume(cachedRomUri)
                    }
                }
            } ?: continuation.resumeWithException(CouldNotFindNdsRomException())
        } ?: continuation.resumeWithException(CouldNotOpenCompressedFileException())
    }

    /** Returns the [RomFileStream] of the ROM in the archive, or null if no ROM entry is found. */
    abstract fun getNdsEntryStreamInFileStream(fileStream: InputStream): RomFileStream?

    class RomFileStream(stream: InputStream, val romFileSize: SizeUnit, val system: RomSystem) : FilterInputStream(stream)
}