package me.magnum.melonds.impl.libretro

import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.image.TempFiles
import java.io.File
import java.io.IOException
import kotlin.time.Duration.Companion.days

/** What matching needs; [details] is null when only that DAT couldn't be had. */
class LibretroDats(val noIntro: NoIntroIndex, val details: LibretroDetailsIndex?)

/** libretro's DATs, downloaded into [getDir] when a ROM needs them and used for two weeks. */
class LibretroDatCache(
    private val getDir: () -> File,
    private val minGames: Int = MIN_GAMES,
    private val logWarning: (String, Throwable?) -> Unit = { message, error -> DebugLog.warn(DebugLog.TAG, message, error) },
    private val download: suspend (LibretroDatFile, File) -> Boolean,
) {

    companion object {
        private val MAX_AGE = 14.days
        // Both hold over 7000 games, so far fewer mean that something is wrong with the file
        private const val MIN_GAMES = 1000
    }

    private val tempFiles = TempFiles()

    /** Null when the names can't be had, which says nothing about any ROM. */
    suspend fun load(): LibretroDats? {
        val noIntro = loadGames(LibretroDatFile.NO_INTRO) ?: return null
        return LibretroDats(NoIntroIndex(noIntro), loadGames(LibretroDatFile.DETAILS)?.let(::LibretroDetailsIndex))
    }

    private suspend fun loadGames(dat: LibretroDatFile): List<DatGame>? {
        val file = File(getDir(), dat.cacheName)
        val age = System.currentTimeMillis() - file.lastModified()
        if (file.isFile && age in 0..MAX_AGE.inWholeMilliseconds) {
            parse(file)?.let { return it }
        }
        // An old copy still knows most games
        return downloadGames(dat, file) ?: if (file.isFile) parse(file) else null
    }

    private suspend fun downloadGames(dat: LibretroDatFile, file: File): List<DatGame>? {
        val tempFile = try {
            tempFiles.create(file)
        } catch (e: IOException) {
            logWarning("Could not make a file for libretro's ${dat.cacheName}", e)
            return null
        }
        return try {
            if (!download(dat, tempFile)) {
                return null
            }
            parse(tempFile)?.also {
                if (!tempFile.renameTo(file) && !(file.delete() && tempFile.renameTo(file))) {
                    logWarning("Could not keep libretro's ${dat.cacheName}, so the next sync downloads it again", null)
                }
            }
        } finally {
            tempFile.delete()
        }
    }

    private suspend fun parse(file: File): List<DatGame>? {
        val context = currentCoroutineContext()
        return try {
            val games = file.inputStream().use { input -> parseDat(input) { context.ensureActive() } }
            if (games.size < minGames) throw MalformedDatException("Only ${games.size} games")
            games
        } catch (e: IOException) {
            context.ensureActive()
            logWarning("Could not read libretro's ${file.name}", e)
            null
        }
    }
}
