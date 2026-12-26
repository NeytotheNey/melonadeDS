package me.magnum.melonds.impl.emulator

import android.content.Context
import android.os.ParcelFileDescriptor
import android.provider.DocumentsContract
import android.system.ErrnoException
import android.system.Os
import android.system.OsConstants
import androidx.core.net.toUri
import me.magnum.melonds.impl.diagnostics.DebugLog

class ContentSaveFiles(private val context: Context) : SaveFiles {

    // The same document has another URI through each folder the player gave access to
    override fun getKey(path: String): String {
        val uri = path.toUri()
        return if (DocumentsContract.isDocumentUri(context, uri)) "${uri.authority}/${DocumentsContract.getDocumentId(uri)}" else path
    }

    override fun read(path: String): ByteArray? {
        return try {
            context.contentResolver.openInputStream(path.toUri())?.use { it.readBytes() }
        } catch (e: Exception) {
            DebugLog.warn(DebugLog.TAG, "Could not read $path", e)
            null
        }
    }

    override fun write(path: String, data: ByteArray) = write(path, "wt", data)

    override fun overwrite(path: String, data: ByteArray) = write(path, "rw", data)

    private fun write(path: String, mode: String, data: ByteArray): Boolean {
        return try {
            val descriptor = context.contentResolver.openFileDescriptor(path.toUri(), mode) ?: return false
            ParcelFileDescriptor.AutoCloseOutputStream(descriptor).use {
                it.write(data)
                flush(descriptor)
            }
            true
        } catch (e: Exception) {
            // A full disk, a lost URI grant (SecurityException) or a provider error
            DebugLog.warn(DebugLog.TAG, "Could not write $path", e)
            false
        }
    }

    private fun flush(descriptor: ParcelFileDescriptor) {
        try {
            Os.fsync(descriptor.fileDescriptor)
        } catch (e: ErrnoException) {
            // A provider that gives a pipe, as some cloud storage does, has nothing to flush
            if (e.errno != OsConstants.EINVAL) {
                throw e
            }
        }
    }
}
