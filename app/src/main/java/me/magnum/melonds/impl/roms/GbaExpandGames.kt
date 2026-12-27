package me.magnum.melonds.impl.roms

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.libretro.crc32Of
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.impl.uridelegates.UriHandler
import java.io.File
import java.io.IOException

/** The GBA games EXPAND knows, by the CRC32 of the whole ROM, which is kept in [cacheFile] so each ROM is read for it only once. */
class GbaExpandGames(
    private val uriHandler: UriHandler,
    private val romFileProcessorFactory: RomFileProcessorFactory,
    json: Json,
    cacheFile: File,
    // A JVM test has no native library to ask
    private val isExpandKnown: (crc32: Int) -> Boolean = { MelonEmulator.isExpandKnown(it) },
) {
    // As crc32Of writes it
    private val crc32Cache = GbaRomHashCache(json, cacheFile, Regex("[0-9A-F]{8}"))

    /** Whether EXPAND knows the GBA game [rom]; false for a ROM that can't be read. */
    suspend fun isKnown(rom: Rom): Boolean = withContext(Dispatchers.IO) {
        readCrc32(rom)?.toLongOrNull(16)?.let { isExpandKnown(it.toInt()) } ?: false
    }

    private fun CoroutineScope.readCrc32(rom: Rom): String? {
        return try {
            crc32Cache.getOrCompute(rom.uri, uriHandler.getUriDocument(rom.uri)) {
                romFileProcessorFactory.getFileRomProcessorForFileName(rom.fileName)?.readRom(rom) { crc32Of(it, GbaRomHash.MAX_ROM_BYTES + 1) { ensureActive() } }
                    ?: throw IOException("The ROM can't be opened")
            }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            // Providers and archives fail in many ways, and any of them only means that the game is not offered EXPAND
            DebugLog.warn(DebugLog.TAG, "Could not read a GBA ROM for its CRC32", e)
            null
        }
    }
}
