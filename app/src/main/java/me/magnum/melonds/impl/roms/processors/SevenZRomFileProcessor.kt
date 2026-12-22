package me.magnum.melonds.impl.roms.processors

import android.app.ActivityManager
import android.content.Context
import androidx.core.content.getSystemService
import me.magnum.melonds.common.uridelegates.UriHandler
import me.magnum.melonds.domain.model.SizeUnit
import me.magnum.melonds.impl.roms.GbaRomHashCache
import me.magnum.melonds.impl.roms.NdsRomCache
import org.apache.commons.compress.archivers.sevenz.SevenZArchiveEntry
import org.apache.commons.compress.archivers.sevenz.SevenZFile
import java.io.FileInputStream
import java.io.InputStream

class SevenZRomFileProcessor(private val context: Context, uriHandler: UriHandler, ndsRomCache: NdsRomCache, gbaHashCache: GbaRomHashCache) :
    CompressedRomFileProcessor(context, uriHandler, ndsRomCache, gbaHashCache) {

    override fun getNdsEntryStreamInFileStream(fileStream: InputStream): RomFileStream? {
        if (fileStream !is FileInputStream) {
            return null
        }

        val deviceMemory = context.getSystemService<ActivityManager>()?.let {
            val memoryInfo = ActivityManager.MemoryInfo()
            it.getMemoryInfo(memoryInfo)
            SizeUnit.Bytes(memoryInfo.totalMem)
        } ?: SizeUnit.Bytes(Int.MAX_VALUE.toLong())

        val sevenZFile = SevenZFile.Builder()
            .setMaxMemoryLimitKb((deviceMemory * 0.1f).toKB().toInt())
            .setSeekableByteChannel(fileStream.channel)
            .get()
        return getNdsEntryInFile(sevenZFile)?.let { entry ->
            val system = getRomFileSystem(entry.name) ?: return null
            RomFileStream(sevenZFile.getInputStream(entry), SizeUnit.Bytes(entry.size), system)
        }
    }

    private fun getNdsEntryInFile(sevenZFile: SevenZFile): SevenZArchiveEntry? {
        do {
            val nextEntry = sevenZFile.nextEntry ?: break
            if (!nextEntry.isDirectory && getRomFileSystem(nextEntry.name) != null) {
                return nextEntry
            }
        } while (true)
        return null
    }
}