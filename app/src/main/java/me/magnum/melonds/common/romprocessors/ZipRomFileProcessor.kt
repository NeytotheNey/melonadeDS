package me.magnum.melonds.common.romprocessors

import android.content.Context
import me.magnum.melonds.common.uridelegates.UriHandler
import me.magnum.melonds.domain.model.SizeUnit
import me.magnum.melonds.impl.roms.GbaRomHashCache
import me.magnum.melonds.impl.roms.NdsRomCache
import java.io.InputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream

class ZipRomFileProcessor(context: Context, uriHandler: UriHandler, ndsRomCache: NdsRomCache, gbaHashCache: GbaRomHashCache) :
    CompressedRomFileProcessor(context, uriHandler, ndsRomCache, gbaHashCache) {

    override fun getNdsEntryStreamInFileStream(fileStream: InputStream): RomFileStream? {
        // ZipInputStream reads its source 512 bytes at a time
        val zipStream = ZipInputStream(fileStream.buffered())
        return getNdsEntryInZipStream(zipStream)?.let { entry ->
            val system = getRomFileSystem(entry.name) ?: return null
            // Buffered because RomProcessor expects each read to fill its array, which a raw ZipInputStream does not do
            RomFileStream(zipStream.buffered(), SizeUnit.Bytes(entry.size), system)
        }
    }

    private fun getNdsEntryInZipStream(inputStream: ZipInputStream): ZipEntry? {
        do {
            val nextEntry = inputStream.nextEntry ?: break
            if (!nextEntry.isDirectory && getRomFileSystem(nextEntry.name) != null) {
                return nextEntry
            }
        } while (true)
        return null
    }
}