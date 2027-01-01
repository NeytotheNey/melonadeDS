package me.magnum.melonds.impl.backup

import android.content.Context
import android.content.SharedPreferences
import android.util.Log
import me.magnum.melonds.impl.backup.SettingsBackupFormat.CONTROLLER_PROFILES_FILE
import me.magnum.melonds.impl.backup.SettingsBackupFormat.DATA_FILES
import me.magnum.melonds.impl.backup.SettingsBackupFormat.GBA_LAYOUTS_FILE
import me.magnum.melonds.impl.backup.SettingsBackupFormat.KEPT_PREF_KEYS
import me.magnum.melonds.impl.backup.SettingsBackupFormat.LAST_VERSION_KEY
import me.magnum.melonds.impl.backup.SettingsBackupFormat.LONG_PREF_KEYS
import me.magnum.melonds.impl.backup.SettingsBackupFormat.READY_MARKER
import me.magnum.melonds.impl.backup.SettingsBackupFormat.SETTINGS_FILE
import me.magnum.melonds.impl.backup.SettingsBackupFormat.STAGING_DIR
import me.magnum.melonds.impl.backup.SettingsBackupFormat.preferencesToJson
import me.magnum.melonds.impl.backup.SettingsBackupFormat.putTypedPreference
import me.magnum.melonds.impl.backup.SettingsBackupFormat.putValue
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.nio.file.StandardCopyOption

/** Applies a staged restore at app start before preferences and migrations, with a rollback snapshot for failures. */
class PendingSettingsRestore(
    private val context: Context,
    private val preferences: SharedPreferences,
) {
    companion object {
        private const val TAG = "PendingSettingsRestore"

        // The data files and preferences from before the restore, built in ROLLBACK_TEMP_DIR and renamed so it's always complete
        private const val ROLLBACK_DIR = "settings_restore_rollback"
        private const val ROLLBACK_TEMP_DIR = "settings_restore_rollback.tmp"
        // In ROLLBACK_DIR when applying failed and the originals have to be put back before anything else
        private const val ROLLBACK_NEEDED_MARKER = "rollback_needed"
        private const val PREFERENCES_SNAPSHOT_FILE = "preferences.json"
        private const val ABSENT_SUFFIX = ".absent"
        private const val TEMP_SUFFIX = ".tmp"
        // Tells the first screen whether the restore worked, read once by consumeResult()
        private const val RESULT_FILE = "settings_restore_result"
        private const val RESULT_SUCCESS = "success"
        private const val RESULT_FAILED = "failed"

        /** True if a restore was applied since the last call, false if one failed and settings were kept, null if none. */
        fun consumeResult(context: Context): Boolean? {
            val resultFile = File(context.filesDir, RESULT_FILE)
            if (!resultFile.isFile) {
                return null
            }

            val result = runCatching { resultFile.readText() }.getOrNull()
            resultFile.delete()
            return when (result) {
                RESULT_SUCCESS -> true
                RESULT_FAILED -> false
                else -> null
            }
        }
    }

    private val filesDir = context.filesDir
    private val stagingDir = File(filesDir, STAGING_DIR)
    private val readyMarker = File(stagingDir, READY_MARKER)
    private val rollbackDir = File(filesDir, ROLLBACK_DIR)
    private val rollbackNeededMarker = File(rollbackDir, ROLLBACK_NEEDED_MARKER)

    fun applyIfPending() {
        // Left behind by an interrupted copy, and not in use since nothing else is running yet
        filesDir.listFiles { file -> file.name.endsWith(".json$TEMP_SUFFIX") }?.forEach { it.delete() }

        when {
            // An earlier attempt failed and couldn't put everything back, so finish that before anything else
            rollbackNeededMarker.isFile -> {
                if (rollBack()) {
                    cleanUp()
                }
            }
            readyMarker.isFile -> applyStagedRestore()
            // Also cleans up after a restore that was only partly staged, or one that finished but wasn't cleaned up
            else -> cleanUp()
        }
    }

    private fun applyStagedRestore() {
        val settingsJson = try {
            JSONObject(File(stagingDir, SETTINGS_FILE).readText())
        } catch (e: Exception) {
            Log.e(TAG, "Failed to read the staged settings", e)
            if (rollbackDir.isDirectory) {
                // An earlier attempt was killed part way, so some files may already be replaced
                failAndRollBack()
            } else {
                writeResult(RESULT_FAILED)
                cleanUp()
            }
            return
        }

        // Only made once, so after an attempt killed part way the snapshot from before it still holds the true originals
        if (!rollbackDir.isDirectory) {
            try {
                createRollbackSnapshot()
            } catch (e: Exception) {
                // Nothing was changed yet
                Log.e(TAG, "Failed to save the current settings before restoring", e)
                writeResult(RESULT_FAILED)
                cleanUp()
                return
            }
        }

        try {
            // A file missing from the backup is removed, so every data file matches the restored "last_version" the migrations expect
            DATA_FILES.forEach { fileName ->
                val stagedFile = File(stagingDir, fileName)
                val destination = File(filesDir, fileName)
                if (stagedFile.isFile) {
                    copyFileSafely(stagedFile, destination)
                } else if (destination.exists() && !destination.delete()) {
                    throw IOException("Could not remove $fileName")
                }
            }
            applyPreferences(settingsJson)
        } catch (e: Exception) {
            Log.e(TAG, "Failed to apply the settings restore. Rolling back", e)
            failAndRollBack()
            return
        }

        writeResult(RESULT_SUCCESS)
        cleanUp()
    }

    private fun failAndRollBack() {
        writeResult(RESULT_FAILED)
        // Written before rolling back, so if the process is killed now, the next start finishes the rollback instead of trying again
        runCatching { rollbackNeededMarker.createNewFile() }
        if (rollBack()) {
            cleanUp()
        }
        // Otherwise the marker and the snapshot are kept, so the next start tries the rollback again
    }

    /** Replaces every preference with the backup's; keys not in the backup reset, except [KEPT_PREF_KEYS]. */
    private fun applyPreferences(settingsJson: JSONObject) {
        val currentPreferences = preferences.all
        // clear() is always applied before the other changes in the same edit, whatever order they are made in
        val editor = preferences.edit().clear()

        currentPreferences.forEach { (key, value) ->
            // A backup without a version is treated as being in the current format, so the migrations don't run on it again
            if (key in KEPT_PREF_KEYS || (key == LAST_VERSION_KEY && !settingsJson.has(LAST_VERSION_KEY))) {
                editor.putValue(key, value)
            }
        }

        for (key in settingsJson.keys()) {
            if (key in KEPT_PREF_KEYS) continue
            // Backups are written with preferencesToJson(), but older ones have plain values without their types
            when (val value = settingsJson.get(key)) {
                is JSONObject -> putTypedPreference(editor, key, value)
                is Boolean -> editor.putBoolean(key, value)
                is Int -> {
                    if (key in LONG_PREF_KEYS) {
                        editor.putLong(key, value.toLong())
                    } else {
                        editor.putInt(key, value)
                    }
                }
                is Long -> editor.putLong(key, value)
                is Double -> editor.putFloat(key, value.toFloat())
                is String -> editor.putString(key, value)
                is JSONArray -> {
                    val set = mutableSetOf<String>()
                    for (i in 0 until value.length()) {
                        set.add(value.getString(i))
                    }
                    editor.putStringSet(key, set)
                }
                is Number -> {
                    if (key in LONG_PREF_KEYS) {
                        editor.putLong(key, value.toLong())
                    } else {
                        editor.putFloat(key, value.toFloat())
                    }
                }
            }
        }

        if (!editor.commit()) {
            throw IOException("Could not save the restored settings")
        }
    }

    /** Snapshots the data files (an empty `.absent` marker for a missing one) and the preferences into [rollbackDir]. */
    private fun createRollbackSnapshot() {
        val tempDir = File(filesDir, ROLLBACK_TEMP_DIR)
        tempDir.deleteRecursively()
        if (!tempDir.mkdirs()) {
            throw IOException("Could not create the rollback folder")
        }

        DATA_FILES.forEach { fileName ->
            val currentFile = File(filesDir, fileName)
            if (currentFile.isFile) {
                currentFile.copyTo(File(tempDir, fileName))
            } else if (!File(tempDir, fileName + ABSENT_SUFFIX).createNewFile()) {
                throw IOException("Could not record that $fileName doesn't exist")
            }
        }
        File(tempDir, PREFERENCES_SNAPSHOT_FILE).writeText(preferencesToJson(preferences.all).toString())

        if (!tempDir.renameTo(rollbackDir)) {
            throw IOException("Could not save the rollback folder")
        }
    }

    /** Puts back the data files and preferences from [rollbackDir]; true if everything was put back. */
    private fun rollBack(): Boolean {
        var succeeded = true

        DATA_FILES.forEach { fileName ->
            try {
                val destination = File(filesDir, fileName)
                val savedFile = File(rollbackDir, fileName)
                if (savedFile.isFile) {
                    copyFileSafely(savedFile, destination)
                } else if (File(rollbackDir, fileName + ABSENT_SUFFIX).isFile) {
                    if (destination.exists() && !destination.delete()) {
                        throw IOException("Could not remove $fileName")
                    }
                } else if (fileName == GBA_LAYOUTS_FILE || fileName == CONTROLLER_PROFILES_FILE) {
                    // A snapshot made before this file existed has no entry for it, so the file is left as it is
                } else {
                    throw IOException("The rollback folder has nothing for $fileName")
                }
            } catch (e: Exception) {
                Log.e(TAG, "Failed to roll back $fileName", e)
                succeeded = false
            }
        }

        try {
            val savedPreferences = JSONObject(File(rollbackDir, PREFERENCES_SNAPSHOT_FILE).readText())
            val editor = preferences.edit().clear()
            putPreferencesFromJson(editor, savedPreferences)
            // commit() updates the in-memory values before writing them, so they are right for this run even if writing fails
            if (!editor.commit()) {
                throw IOException("Could not save the previous settings")
            }
        } catch (e: Exception) {
            Log.e(TAG, "Failed to roll back the preferences", e)
            succeeded = false
        }

        return succeeded
    }

    /** Removes both markers before any folder, since deleteRecursively() has no order and a stray marker would re-run on partial data. */
    private fun cleanUp() {
        readyMarker.delete()
        rollbackNeededMarker.delete()
        stagingDir.deleteRecursively()
        rollbackDir.deleteRecursively()
        File(filesDir, ROLLBACK_TEMP_DIR).deleteRecursively()
    }

    private fun writeResult(result: String) {
        runCatching { File(filesDir, RESULT_FILE).writeText(result) }
            .onFailure { Log.w(TAG, "Failed to save the restore result", it) }
    }

    /** Copies to a temporary file, then swaps it in, so [destination] stays intact if the copy fails. */
    private fun copyFileSafely(source: File, destination: File) {
        val tempFile = File(destination.parentFile, destination.name + TEMP_SUFFIX)
        try {
            source.copyTo(tempFile, overwrite = true)
            Files.move(tempFile.toPath(), destination.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
        } catch (e: Exception) {
            tempFile.delete()
            throw e
        }
    }

    private fun putPreferencesFromJson(editor: SharedPreferences.Editor, json: JSONObject) {
        for (key in json.keys()) {
            putTypedPreference(editor, key, json.getJSONObject(key))
        }
    }
}
