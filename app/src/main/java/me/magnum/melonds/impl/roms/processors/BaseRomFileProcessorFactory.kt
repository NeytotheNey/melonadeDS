package me.magnum.melonds.impl.roms.processors

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile

abstract class BaseRomFileProcessorFactory(private val context: Context) : RomFileProcessorFactory {
    /** Returns the RomFileProcessor for [extension] (lowercase), or null if none supports it. */
    abstract fun getRomFileProcessorForFileExtension(extension: String): RomFileProcessor?

    override fun getFileRomProcessorForDocument(romDocument: DocumentFile): RomFileProcessor? {
        val fileName = romDocument.name ?: return null
        return getFileRomProcessorForFileName(fileName)
    }

    override fun getFileRomProcessorForFileName(fileName: String): RomFileProcessor? {
        val lastDotIndex = fileName.lastIndexOf('.')
        if (lastDotIndex < 0) return null

        val extension = fileName.substring(lastDotIndex + 1).lowercase()
        return getRomFileProcessorForFileExtension(extension)
    }

    override fun getFileRomProcessorForDocument(romUri: Uri): RomFileProcessor? {
        val romDocument = DocumentFile.fromSingleUri(context, romUri) ?: return null
        return getFileRomProcessorForDocument(romDocument)
    }
}