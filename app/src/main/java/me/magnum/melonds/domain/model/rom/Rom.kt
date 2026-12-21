package me.magnum.melonds.domain.model.rom

import android.net.Uri
import me.magnum.melonds.domain.model.rom.config.RomConfig
import java.util.*
import kotlin.time.Duration

data class Rom(
    val name: String,
    val developerName: String,
    val fileName: String,
    val uri: Uri,
    val parentTreeUri: Uri?,
    val config: RomConfig,
    val lastPlayed: Date? = null,
    val isDsiWareTitle: Boolean,
    val retroAchievementsHash: String,
    val totalPlayTime: Duration = Duration.ZERO,
    val system: RomSystem = RomSystem.DS,
    // The file's size and last change when the scan last read it, null when unknown; a scan reads a file again unless both match
    val fileSize: Long? = null,
    val fileLastModified: Long? = null,
) {

    fun hasSameFileAsRom(other: Rom): Boolean {
        return uri == other.uri
    }
}