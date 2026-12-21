package me.magnum.melonds.common

import android.content.Context
import android.util.Log
import androidx.core.net.toUri
import me.magnum.melonds.common.uridelegates.UriHandler
import java.io.FileNotFoundException

class UriFileHandler(private val context: Context, private val uriHandler: UriHandler) {
    companion object {
        private const val TAG = "UriFileHandler"
        private const val FILE_NOT_FOUND = -1
        private val writeModeChars = listOf("w", "a")
    }

    fun open(uriString: String, mode: String): Int {
        val uri = uriString.toUri()

        var isWriteMode = false
        if (mode.findAnyOf(writeModeChars) != null) {
            isWriteMode = true
        }

        // Any failure reads as a missing file: an exception would reach native code, which can't handle it
        return try {
            if (isWriteMode) {
                if (uriHandler.fileExists(uri)) {
                    context.contentResolver.openFileDescriptor(uri, mode)?.detachFd()
                } else {
                    uriHandler.createFileDocument(uri)?.let { document ->
                        context.contentResolver.openFileDescriptor(document.uri, mode)?.detachFd()
                    }
                }
            } else {
                context.contentResolver.openFileDescriptor(uri, mode)?.detachFd()
            }
        } catch (_: FileNotFoundException) {
            null
        } catch (e: Exception) {
            // A lost URI grant (SecurityException) or a provider error
            Log.w(TAG, "Failed to open $uri in mode $mode", e)
            null
        } ?: FILE_NOT_FOUND
    }
}