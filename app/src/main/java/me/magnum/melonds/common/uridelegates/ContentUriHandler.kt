package me.magnum.melonds.common.uridelegates

import android.content.Context
import android.database.Cursor
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import androidx.documentfile.provider.DocumentFile
import me.magnum.melonds.impl.diagnostics.DebugLog

class ContentUriHandler(private val context: Context) : UriHandler {

    private companion object {
        val CHILD_PROJECTION = arrayOf(Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED)
    }

    override fun fileExists(uri: Uri): Boolean {
        return getUriDocument(uri)?.exists() == true
    }

    override fun createFileDocument(uri: Uri): DocumentFile? {
        // We can't reliably create a document from a target URI. We need the parent tree URI and document name at least.
        return null
    }

    override fun getUriDocument(uri: Uri): DocumentFile? {
        return DocumentFile.fromSingleUri(context, uri)
    }

    override fun getUriTreeDocument(uri: Uri): DocumentFile? {
        return DocumentFile.fromTreeUri(context, uri)
    }

    override fun listChildren(directoryUri: Uri): List<ChildDocument>? {
        return try {
            // As DocumentFile.fromTreeUri: a tree URI names its root, a tree URI with a document part names that document
            val directoryId = if (DocumentsContract.isTreeUri(directoryUri) && directoryUri.pathSegments.size >= 4) {
                DocumentsContract.getDocumentId(directoryUri)
            } else {
                DocumentsContract.getTreeDocumentId(directoryUri)
            }
            val childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(directoryUri, directoryId)
            context.contentResolver.query(childrenUri, CHILD_PROJECTION, null, null, null)?.use { cursor ->
                val children = ArrayList<ChildDocument>(cursor.count.coerceAtLeast(0))
                while (cursor.moveToNext()) {
                    val documentId = cursor.getString(0) ?: continue
                    children.add(
                        ChildDocument(
                            uri = DocumentsContract.buildDocumentUriUsingTree(directoryUri, documentId),
                            name = cursor.getString(1),
                            mimeType = cursor.getString(2),
                            size = cursor.longOrNull(3),
                            lastModified = cursor.longOrNull(4),
                        )
                    )
                }
                children
            }
        } catch (e: Exception) {
            // A revoked permission, an unmounted card or a provider that died; the caller treats the listing as unknown
            DebugLog.warn(DebugLog.TAG, "Could not list $directoryUri", e)
            null
        }
    }

    private fun Cursor.longOrNull(column: Int): Long? {
        return if (isNull(column)) null else getLong(column)
    }
}
