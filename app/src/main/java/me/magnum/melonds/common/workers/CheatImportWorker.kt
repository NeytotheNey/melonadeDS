package me.magnum.melonds.common.workers

import android.content.Context
import android.content.pm.ServiceInfo
import android.content.res.AssetFileDescriptor
import android.net.Uri
import android.os.Build
import android.util.Log
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import androidx.core.net.toUri
import androidx.documentfile.provider.DocumentFile
import androidx.hilt.work.HiltWorker
import androidx.work.CoroutineWorker
import androidx.work.ForegroundInfo
import androidx.work.WorkerParameters
import androidx.work.workDataOf
import dagger.assisted.Assisted
import dagger.assisted.AssistedInject
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import me.magnum.melonds.MelonDSApplication
import me.magnum.melonds.R
import me.magnum.melonds.common.cheats.CheatDatabaseParser
import me.magnum.melonds.common.cheats.CheatDatabaseParserListener
import me.magnum.melonds.common.cheats.ProgressTrackerInputStream
import me.magnum.melonds.common.cheats.UsrCheatDatabaseParser
import me.magnum.melonds.common.cheats.XmlCheatDatabaseParser
import me.magnum.melonds.domain.model.CheatDatabase
import me.magnum.melonds.domain.model.Game
import me.magnum.melonds.domain.repositories.CheatsRepository
import java.util.UUID

@HiltWorker
class CheatImportWorker @AssistedInject constructor(
    @Assisted appContext: Context,
    @Assisted workerParams: WorkerParameters,
    private val cheatsRepository: CheatsRepository
) : CoroutineWorker(appContext, workerParams) {

    companion object {
        const val KEY_URI = "uri"
        const val KEY_PROGRESS_RELATIVE = "progress_relative"
        const val KEY_PROGRESS_ITEM = "progress_item"

        private const val NOTIFICATION_ID_CHEATS_IMPORT = 100
        private const val TAG = "CheatImportWorker"
    }

    override suspend fun doWork(): Result {
        setForeground(createForegroundInfo(null, 0, true))

        val uri = inputData.getString(KEY_URI)?.toUri() ?: return Result.failure()

        try {
            val databaseDocument = DocumentFile.fromSingleUri(applicationContext, uri)
            if (databaseDocument?.isFile != true) {
                return Result.failure()
            }

            val totalFileSize = applicationContext.contentResolver.openAssetFileDescriptor(uri, "r")?.use {
                val length = it.length
                if (length == AssetFileDescriptor.UNKNOWN_LENGTH) {
                    null
                } else {
                    length
                }
            }

            val databaseExtension = databaseDocument.name?.substringAfterLast('.')
            val parser = when (databaseExtension) {
                "xml" -> XmlCheatDatabaseParser()
                "dat" -> UsrCheatDatabaseParser()
                else -> {
                    return Result.failure()
                }
            }

            return parseCheatDatabase(uri, parser, totalFileSize)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            Log.e(TAG, "Cheat import failed", e)
            return Result.failure()
        }
    }

    /** The new cheats replace the imported ones only once the whole file is parsed; a failed or cancelled import deletes what it added. */
    private suspend fun parseCheatDatabase(uri: Uri, parser: CheatDatabaseParser, totalFileSize: Long?): Result {
        val oldDatabaseIds = cheatsRepository.getImportedCheatDatabaseIds()
        var newDatabase: CheatDatabase? = null
        var newDatabaseName: String? = null
        var isParsed = false
        // Set only once the old databases are deleted, so anything before that, a cancel too, deletes the new one instead
        var isReplaced = false

        try {
            val inputStream = applicationContext.contentResolver.openInputStream(uri) ?: return Result.failure()
            // The parser returns when the file ends. It calls onDatabaseParseStart() and onParseComplete() on this thread, and may call
            // onGameParseStart() and onGameParsed() from its worker threads, one call at a time (UsrCheatDatabaseParser holds the
            // listener's lock), so those two only write to the database and post the progress
            inputStream.use {
                val progressTrackerStream = ProgressTrackerInputStream(it)
                parser.parseCheatDatabase(progressTrackerStream, object : CheatDatabaseParserListener {
                    // The name is unique, and an old database can have the file's name, so the new one gets its name at the swap. The
                    // temporary name is new for each run: a row that a killed run left behind keeps its own
                    override fun onDatabaseParseStart(databaseName: String): CheatDatabase = runBlocking {
                        newDatabaseName = databaseName
                        cheatsRepository.addCheatDatabase("__importing_cheat_database_${UUID.randomUUID()}").also { newDatabase = it }
                    }

                    override fun onGameParseStart(gameName: String) {
                        val readProgress = if (totalFileSize != null) {
                            (progressTrackerStream.totalReadBytes.toDouble() / totalFileSize * 100).toInt()
                        } else {
                            0
                        }

                        setForegroundAsync(createForegroundInfo(gameName, readProgress, totalFileSize == null))
                        setProgressAsync(workDataOf(
                            KEY_PROGRESS_RELATIVE to readProgress / 100f,
                            KEY_PROGRESS_ITEM to gameName
                        ))
                    }

                    override fun onGameParsed(game: Game): Unit = runBlocking {
                        cheatsRepository.addGameCheats(game)
                    }

                    override fun onParseComplete() {
                        isParsed = true
                    }
                })
            }

            val importedDatabaseId = newDatabase?.id
            val importedDatabaseName = newDatabaseName
            if (isParsed && importedDatabaseId != null && importedDatabaseName != null) {
                // A cancel doesn't stop the blocking parse, so it's checked here; it then rolls back below and keeps the old databases
                currentCoroutineContext().ensureActive()
                // Not cancellable, so a cancel can't come between the committed delete and the flag, which would delete both
                withContext(NonCancellable) {
                    cheatsRepository.replaceImportedCheatDatabases(importedDatabaseId, importedDatabaseName)
                    isReplaced = true
                }
                return Result.success()
            }
        } finally {
            // Also when the swap above failed: its transaction left the old databases as they were
            if (!isReplaced && newDatabase != null) {
                withContext(NonCancellable) {
                    cheatsRepository.deleteImportedCheatDatabases(keptDatabaseIds = oldDatabaseIds)
                }
            }
        }
        return Result.failure()
    }

    private fun createForegroundInfo(gameName: String?, progress: Int, indeterminate: Boolean): ForegroundInfo {
        val notification = NotificationCompat.Builder(applicationContext, MelonDSApplication.NOTIFICATION_CHANNEL_ID_BACKGROUND_TASKS)
                .setPriority(NotificationCompat.PRIORITY_LOW)
                .setSubText(applicationContext.getString(R.string.importing_cheats))
                .setContentTitle(gameName ?: "")
                .setColor(ContextCompat.getColor(applicationContext, R.color.m3Primary))
                .setSmallIcon(R.drawable.ic_melon_small)
                .setProgress(100, progress, indeterminate)
                .build()

        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            ForegroundInfo(NOTIFICATION_ID_CHEATS_IMPORT, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
        } else {
            ForegroundInfo(NOTIFICATION_ID_CHEATS_IMPORT, notification)
        }
    }
}