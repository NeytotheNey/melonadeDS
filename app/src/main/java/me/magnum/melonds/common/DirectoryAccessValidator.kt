package me.magnum.melonds.common

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile

/** Finds directories without write access, such as compressed files picked as directories. */
class DirectoryAccessValidator(private val context: Context) {

    enum class DirectoryAccessResult {
        OK,

        READ_ONLY,

        NOT_FOUND
    }

    companion object {
        private val readOnlyExtensions = listOf("zip", "7z", "rar", "tar")
    }

    fun getDirectoryAccessForPermission(directoryUri: Uri, permission: Permission): DirectoryAccessResult {
        val directoryDocument = DocumentFile.fromTreeUri(context, directoryUri) ?: return DirectoryAccessResult.NOT_FOUND
        val directoryName = directoryDocument.name ?: return DirectoryAccessResult.NOT_FOUND

        // If only read access is required, we don't need to check if we might be dealing with unwanted directories
        if (permission == Permission.READ) {
            return DirectoryAccessResult.OK
        }

        // A compressed file may still count as a directory here, so the extension check below catches it too
        if (directoryDocument.isFile) {
            return DirectoryAccessResult.READ_ONLY
        }

        val extension = directoryName.substringAfterLast('.', "")
        if (extension.isEmpty()) {
            // A name without an extension is taken to be a real directory
            return DirectoryAccessResult.OK
        }

        return if (readOnlyExtensions.contains(extension)) {
            DirectoryAccessResult.READ_ONLY
        } else {
            DirectoryAccessResult.OK
        }
    }
}