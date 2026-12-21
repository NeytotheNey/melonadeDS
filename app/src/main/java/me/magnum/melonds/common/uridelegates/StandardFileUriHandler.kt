package me.magnum.melonds.common.uridelegates

import android.net.Uri
import android.provider.DocumentsContract
import androidx.documentfile.provider.DocumentFile
import java.io.File

class StandardFileUriHandler : UriHandler {
    override fun fileExists(uri: Uri): Boolean {
        return uri.path?.let {
            File(it).isFile
        } ?: false
    }

    override fun createFileDocument(uri: Uri): DocumentFile? {
        val filePath = uri.path?.let { File(it) } ?: return null
        val fileName = filePath.name
        val parentDocument = filePath.parentFile?.let { DocumentFile.fromFile(it) } ?: return null
        return parentDocument.createFile("*/*", fileName)
    }

    override fun getUriDocument(uri: Uri): DocumentFile? {
        return uri.path?.let {
            DocumentFile.fromFile(File(it))
        }
    }

    override fun getUriTreeDocument(uri: Uri): DocumentFile? {
        return getUriDocument(uri)
    }

    override fun listChildren(directoryUri: Uri): List<ChildDocument>? {
        val files = directoryUri.path?.let { File(it).listFiles() } ?: return null
        return files.map { file ->
            val isDirectory = file.isDirectory
            ChildDocument(
                uri = Uri.fromFile(file),
                name = file.name,
                mimeType = if (isDirectory) DocumentsContract.Document.MIME_TYPE_DIR else null,
                size = if (isDirectory) null else file.length(),
                lastModified = file.lastModified(),
            )
        }
    }
}
