package me.magnum.melonds.impl.roms

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.crest.crestSeed
import me.magnum.melonds.ui.common.crest.gameTint
import me.magnum.melonds.ui.common.crest.iconTint
import me.magnum.melonds.ui.romlist.isBlankIcon
import java.io.File
import java.util.Collections
import java.util.concurrent.ConcurrentHashMap

/** Provider for ROM icons with a memory and disk cache; the disk file name is the hash of the ROM's URI. */
class RomIconProvider(private val context: Context, private val romFileProcessorFactory: RomFileProcessorFactory) {
    companion object {
        private const val ICON_CACHE_DIR = "rom_icons"
        private val NO_ICON = CachedRomIcon(null, false, null)
    }

    /** A loaded icon, with [bitmap] null for a ROM that has none; [isBlank] and [tint] (null without a color) are found once, when it loads. */
    class CachedRomIcon(val bitmap: Bitmap?, val isBlank: Boolean, val tint: Int?)

    private val iconAccessScope = Dispatchers.IO.limitedParallelism(1)
    private val memoryIconCache = ConcurrentHashMap<String, CachedRomIcon>()
    private val romIconLocks = Collections.synchronizedMap(mutableMapOf<String, Mutex>())

    suspend fun getRomIcon(rom: Rom): Bitmap? {
        return loadRomIcon(rom).bitmap
    }

    /** The icon if it is in memory, with no I/O and no wait, so a composition can read it; null means [loadRomIcon] must load it. */
    fun getCachedRomIcon(rom: Rom): CachedRomIcon? {
        // A GBA cartridge has no banner icon
        if (rom.system == RomSystem.GBA) return NO_ICON
        return memoryIconCache[romHash(rom)]
    }

    suspend fun loadRomIcon(rom: Rom): CachedRomIcon {
        if (rom.system == RomSystem.GBA) return NO_ICON
        return withContext(Dispatchers.Default) {
            val romHash = romHash(rom)
            getRomIconLock(romHash).withLock {
                loadIconFromMemory(romHash, rom)
            }
        }
    }

    /** The ROM's ARGB tint if its icon is in memory, with no I/O and no wait, so a composition can read it; null means [loadGameTint] must load it. */
    fun getCachedGameTint(rom: Rom): Int? {
        return getCachedRomIcon(rom)?.let { gameTint(it.tint, crestSeed(rom)) }
    }

    suspend fun loadGameTint(rom: Rom): Int {
        return gameTint(loadRomIcon(rom).tint, crestSeed(rom))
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

    private fun romHash(rom: Rom): String {
        return rom.uri.hashCode().toString()
    }

    private suspend fun loadIconFromMemory(hash: String, rom: Rom): CachedRomIcon {
        memoryIconCache[hash]?.let { return it }

        val icon = loadIconFromDisk(hash, rom)?.let(::describeIcon) ?: NO_ICON
        memoryIconCache[hash] = icon
        return icon
    }

    private fun describeIcon(bitmap: Bitmap): CachedRomIcon {
        val pixels = IntArray(bitmap.width * bitmap.height)
        bitmap.getPixels(pixels, 0, bitmap.width, 0, 0, bitmap.width, bitmap.height)
        val isBlank = pixels.isEmpty() || isBlankIcon(pixels)
        return CachedRomIcon(bitmap, isBlank, if (isBlank) null else iconTint(pixels))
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