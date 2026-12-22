package me.magnum.melonds.common

import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.provider.DocumentsContract
import me.magnum.melonds.domain.model.rom.Rom

class UriPermissionManager(private val context: Context) {

    fun persistDirectoryPermissions(directoryUri: Uri, permission: Permission) {
        val flags = permission.toFlags()
        context.contentResolver.takePersistableUriPermission(directoryUri, flags)
    }

    /** Gives back a persisted directory permission, if the app holds it. */
    fun releaseDirectoryPermissions(directoryUri: Uri, permission: Permission) {
        val flags = permission.toFlags()
        try {
            context.contentResolver.releasePersistableUriPermission(directoryUri, flags)
        } catch (e: SecurityException) {
            // Not held, so there's nothing to release
        }
    }

    /** Only for a ROM from the library's folder, since picking that folder again can't give access to any other file. */
    fun isRomFolderAccessLost(rom: Rom): Boolean {
        return rom.parentTreeUri != null && DocumentsContract.isTreeUri(rom.parentTreeUri) &&
            context.checkCallingOrSelfUriPermission(rom.uri, Intent.FLAG_GRANT_READ_URI_PERMISSION) != PackageManager.PERMISSION_GRANTED
    }

    fun persistFilePermissions(fileUri: Uri, permission: Permission) {
        val flags = permission.toFlags()
        context.contentResolver.takePersistableUriPermission(fileUri, flags)
    }
}