package me.magnum.melonds.common.uridelegates

import android.net.Uri
import android.provider.DocumentsContract
import androidx.documentfile.provider.DocumentFile

/** One entry of a directory listing; a value the provider did not give is null. */
data class ChildDocument(val uri: Uri, val name: String?, val mimeType: String?, val size: Long?, val lastModified: Long?) {
    val isDirectory: Boolean get() = mimeType == DocumentsContract.Document.MIME_TYPE_DIR
}

interface UriHandler {
    fun fileExists(uri: Uri): Boolean
    fun createFileDocument(uri: Uri): DocumentFile?
    fun getUriDocument(uri: Uri): DocumentFile?
    fun getUriTreeDocument(uri: Uri): DocumentFile?

    /** The children of [directoryUri] from one provider query, with the URIs listFiles() gives; null when the query failed. */
    fun listChildren(directoryUri: Uri): List<ChildDocument>?
}
