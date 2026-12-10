package me.magnum.melonds.impl.emulator

import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import java.time.format.DateTimeParseException
import java.time.format.ResolverStyle

/** Save backup rules, free of Android for tests: Game.sav becomes save-backups/Game.sav.20261119-114707.bak. */
object SaveBackupNames {

    const val FOLDER_NAME = "save-backups"
    // The "Backups to keep per game" setting's default
    const val DEFAULT_KEEP = 10
    // Never fewer: with 1, booting right after a restore would prune both the restored backup and the one made before the restore
    const val MIN_KEEP = 3

    private const val EXTENSION = ".bak"
    private val TIMESTAMP_PATTERN = Regex("""\d{8}-\d{6}""")
    private val TIMESTAMP_FORMAT = DateTimeFormatter.ofPattern("uuuuMMdd-HHmmss").withResolverStyle(ResolverStyle.STRICT)

    data class Entry<T>(val file: T, val time: LocalDateTime)

    fun backupName(saveFileName: String, time: LocalDateTime): String {
        return "$saveFileName.${time.format(TIMESTAMP_FORMAT)}$EXTENSION"
    }

    /** When the backup was made, or null if [fileName] isn't one of [saveFileName]'s backups. */
    fun parseTime(saveFileName: String, fileName: String): LocalDateTime? {
        val prefix = "$saveFileName."
        // The length check stops "Game.sav.bak" from matching both ends with the same dot
        if (fileName.length < prefix.length + EXTENSION.length || !fileName.startsWith(prefix) || !fileName.endsWith(EXTENSION)) {
            return null
        }
        val timestamp = fileName.substring(prefix.length, fileName.length - EXTENSION.length)
        if (!TIMESTAMP_PATTERN.matches(timestamp)) {
            return null
        }
        return try {
            LocalDateTime.parse(timestamp, TIMESTAMP_FORMAT)
        } catch (e: DateTimeParseException) {
            null
        }
    }

    /** [saveFileName]'s backups among [files], newest first by the time in their names, not the file times. */
    fun <T> newestFirst(saveFileName: String, files: Collection<T>, nameOf: (T) -> String?): List<Entry<T>> {
        return files.mapNotNull { file ->
            val name = nameOf(file) ?: return@mapNotNull null
            parseTime(saveFileName, name)?.let { Entry(file, it) }
        }.sortedWith(compareByDescending<Entry<T>> { it.time }.thenByDescending { nameOf(it.file) })
    }

    /** The "Backups to keep per game" value as a count; unreadable gives the default, below [MIN_KEEP] gives [MIN_KEEP]. */
    fun parseKeepCount(value: String?): Int {
        return (value?.toIntOrNull() ?: DEFAULT_KEEP).coerceAtLeast(MIN_KEEP)
    }

    /** The backups to delete so only the newest [keep] stay; protected ones are never deleted. */
    fun <T> toPrune(newestFirst: List<T>, keep: Int, isProtected: (T) -> Boolean = { false }): List<T> {
        return newestFirst.drop(keep.coerceAtLeast(MIN_KEEP)).filterNot(isProtected)
    }

    enum class ReadCheck {
        USABLE,
        /** No file, or an empty one: nothing that a restore could lose */
        NOTHING_TO_BACK_UP,
        /** The file is there but couldn't be read, or read short */
        UNUSABLE,
    }

    /** Judges a whole-file read by the bytes read, since a provider's reported length is optional and can be 0. */
    fun checkRead(data: ByteArray?, reportedLength: Long, fileExists: () -> Boolean): ReadCheck {
        if (data == null) {
            return if (fileExists()) ReadCheck.UNUSABLE else ReadCheck.NOTHING_TO_BACK_UP
        }
        if (reportedLength > 0L && data.size.toLong() != reportedLength) {
            return ReadCheck.UNUSABLE
        }
        return if (data.isEmpty()) ReadCheck.NOTHING_TO_BACK_UP else ReadCheck.USABLE
    }

    /** True when the save equals the newest backup, so no new one is needed. */
    fun isSameAsNewest(save: ByteArray, newestBackup: ByteArray?): Boolean {
        return newestBackup != null && save.contentEquals(newestBackup)
    }
}
