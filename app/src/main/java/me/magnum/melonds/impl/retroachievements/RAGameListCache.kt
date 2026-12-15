package me.magnum.melonds.impl.retroachievements

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.serialization.SerializationException
import kotlinx.serialization.builtins.ListSerializer
import kotlinx.serialization.json.Json
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.utils.sizeIfFileExists
import me.magnum.melonds.utils.writeFileAtomically
import me.magnum.rcheevosapi.RAWebApi
import me.magnum.rcheevosapi.model.RAGameListEntry
import java.io.File
import java.io.IOException
import kotlin.math.abs
import kotlin.time.Duration.Companion.days

/** Every DS, DSi and GBA game on RetroAchievements, one `API_GetGameList` call per console, kept in [file] for [MAX_AGE]. */
class RAGameListCache(
    private val webApi: RAWebApi,
    private val json: Json,
    private val file: File,
    private val oldFile: File? = null,
    private val now: () -> Long = System::currentTimeMillis,
) {

    companion object {
        // New DS games reach RetroAchievements slowly, and the docs ask clients to cache this list hard
        val MAX_AGE = 30.days
        const val CONSOLE_ID_DS = 18
        const val CONSOLE_ID_DSI = 78
        const val CONSOLE_ID_GBA = 5
        private val CONSOLE_IDS = RomSystem.entries.flatMap(::consoleIds)
        // The three lists together are well under a megabyte
        private const val MAX_FILE_BYTES = 32L * 1024 * 1024

        /** The RetroAchievements consoles whose games a ROM of [system] can be. */
        fun consoleIds(system: RomSystem): List<Int> {
            return when (system) {
                RomSystem.DS -> listOf(CONSOLE_ID_DS, CONSOLE_ID_DSI)
                RomSystem.GBA -> listOf(CONSOLE_ID_GBA)
            }
        }
    }

    private val listSerializer = ListSerializer(RAGameListEntry.serializer())
    private val mutex = Mutex()

    /** The cached list, downloaded first when missing or too old; an old list is still used if the download fails. */
    suspend fun getGames(): Result<List<RAGameListEntry>> = mutex.withLock {
        withContext(Dispatchers.IO) {
            // The list of an earlier build has no GBA games and would be served for up to MAX_AGE, so the list moved to [file]
            oldFile?.delete()
            val age = file.takeIf { it.isFile }?.let { now() - it.lastModified() }
            val cached = readFile()
            // Ages either way, since a file stamped later than now only says the clock moved
            if (cached != null && age != null && abs(age) <= MAX_AGE.inWholeMilliseconds) {
                return@withContext Result.success(cached)
            }

            downloadAll()
                .onSuccess(::writeFile)
                .recoverCatching { error -> cached ?: throw error }
        }
    }

    private suspend fun downloadAll(): Result<List<RAGameListEntry>> {
        val games = mutableListOf<RAGameListEntry>()
        CONSOLE_IDS.forEach { consoleId ->
            games += webApi.getGameList(consoleId).getOrElse { return Result.failure(it) }
        }
        return Result.success(games)
    }

    private fun readFile(): List<RAGameListEntry>? {
        return try {
            val size = sizeIfFileExists(file) ?: return null
            if (size > MAX_FILE_BYTES) {
                return null
            }
            json.decodeFromString(listSerializer, file.readText())
        } catch (_: IOException) {
            null
        } catch (_: SerializationException) {
            // A broken file is downloaded again
            null
        }
    }

    private fun writeFile(games: List<RAGameListEntry>) {
        try {
            file.parentFile?.mkdirs()
            writeFileAtomically(file) { output ->
                output.write(json.encodeToString(listSerializer, games).toByteArray())
                true
            }
        } catch (_: IOException) {
            // The list in hand still works; the next search downloads it again
        }
    }
}
