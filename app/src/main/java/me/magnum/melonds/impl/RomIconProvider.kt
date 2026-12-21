package me.magnum.melonds.impl

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import me.magnum.melonds.common.romprocessors.RomFileProcessorFactory
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import java.io.File
import java.util.Collections
import java.util.concurrent.ConcurrentHashMap

/** Provider for ROM icons with a memory and disk cache; the disk file name is the hash of the ROM's URI. */
class RomIconProvider(private val context: Context, private val romFileProcessorFactory: RomFileProcessorFactory) {
    companion object {
        private const val ICON_CACHE_DIR = "rom_icons"
    }

    /** A loaded icon, or null for a ROM that has none, since the map can't hold a null value. */
    private class CachedIcon(val bitmap: Bitmap?)

    private val iconAccessScope = Dispatchers.IO.limitedParallelism(1)
    private val memoryIconCache = ConcurrentHashMap<String, CachedIcon>()
    private val romIconLocks = Collections.synchronizedMap(mutableMapOf<String, Mutex>())

    suspend fun getRomIcon(rom: Rom): Bitmap? {
        // A GBA cartridge has no banner icon
        if (rom.system == RomSystem.GBA) return null
        return withContext(Dispatchers.Default) {
            val romHash = rom.uri.hashCode().toString()
            getRomIconLock(romHash).withLock {
                loadIconFromMemory(romHash, rom)
            }
        }
    }

    /** Forgets each "no icon" result, so the next request reads the ROM again; a read can fail only for now, or the file can change. */
    fun forgetMissingIcons() {
        memoryIconCache.values.removeAll { it.bitmap == null }
    }

    fun clearIconCache() {
        memoryIconCache.clear()
        val iconCacheDir = getIconCacheDir() ?: return
        if (iconCacheDir.isDirectory) {
            iconCacheDir.deleteRecursively()
        }
    }

    private fun getRomIconLock(romHash: String): Mutex {
        synchronized(romIconLocks) {
            return romIconLocks.getOrPut(romHash) {
                Mutex()
            }
        }
    }

    private suspend fun loadIconFromMemory(hash: String, rom: Rom): Bitmap? {
        memoryIconCache[hash]?.let { return it.bitmap }

        val bitmap = loadIconFromDisk(hash, rom)
        memoryIconCache[hash] = CachedIcon(bitmap)
        return bitmap
    }

    private suspend fun loadIconFromDisk(hash: String, rom: Rom): Bitmap? = withContext(iconAccessScope) {
        val iconCacheDir = getIconCacheDir()
        if (iconCacheDir?.isDirectory == true) {
            val iconFile = File(iconCacheDir, hash)
            if (iconFile.isFile) {
                return@withContext BitmapFactory.decodeFile(iconFile.absolutePath)
            }
        }

        val romDocument = DocumentFile.fromSingleUri(context, rom.uri) ?: return@withContext null
        val romProcessor = romFileProcessorFactory.getFileRomProcessorForDocument(romDocument) ?: return@withContext null
        val bitmap = romProcessor.getRomIcon(rom)
        if (bitmap != null && iconCacheDir != null) {
            saveRomIcon(hash, bitmap)
        }
        bitmap
    }

    private fun saveRomIcon(romHash: String, icon: Bitmap) {
        val iconCacheDir = getIconCacheDir() ?: return
        if (iconCacheDir.isDirectory || iconCacheDir.mkdirs()) {
            val iconFile = File(iconCacheDir, romHash)
            try {
                iconFile.outputStream().use {
                    icon.compress(Bitmap.CompressFormat.PNG, 100, it)
                }
            } catch (_: Exception) {
                // Ignore errors
            }
        }
    }

    private fun getIconCacheDir(): File? {
        return context.externalCacheDir?.let { File(it, ICON_CACHE_DIR) }
    }
}