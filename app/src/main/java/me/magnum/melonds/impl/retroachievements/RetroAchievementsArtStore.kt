package me.magnum.melonds.impl.retroachievements

import me.magnum.melonds.impl.image.ArtFileStore
import java.io.File

/** The art kinds in the order a tile prefers them. */
enum class RetroAchievementsArtKind(val fileSuffix: String) {
    BOX_ART("box_art"),
    TITLE("title"),
    ICON("icon"),
}

data class RetroAchievementsArt(val kind: RetroAchievementsArtKind, val file: File)

/** The art from RetroAchievements, one `<game id>_<kind>.png` per game and kind. */
class RetroAchievementsArtStore(getRootDir: () -> File?) : ArtFileStore(getRootDir) {

    fun exists(gameId: Long, kind: RetroAchievementsArtKind): Boolean {
        return fileFor(fileName(gameId, kind))?.isFile == true
    }

    /** The best art there is for the game. */
    fun findArt(gameId: Long): RetroAchievementsArt? {
        return findArt(listOf(gameId))[gameId]
    }

    /** The best art for each game that has any, looking through the folder once. */
    fun findArt(gameIds: Collection<Long>): Map<Long, RetroAchievementsArt> {
        val fileNames = listFileNames()
        return gameIds.distinct().mapNotNull { gameId ->
            val kind = RetroAchievementsArtKind.entries.firstOrNull { fileName(gameId, it) in fileNames } ?: return@mapNotNull null
            fileFor(fileName(gameId, kind))?.let { gameId to RetroAchievementsArt(kind, it) }
        }.toMap()
    }

    fun save(gameId: Long, kind: RetroAchievementsArtKind, bytes: ByteArray, expectedClearCount: Int = clearCount): SaveResult {
        return saveFile(fileName(gameId, kind), bytes, expectedClearCount)
    }

    fun deleteArt(gameId: Long) {
        deleteFiles(RetroAchievementsArtKind.entries.map { fileName(gameId, it) })
    }

    private fun fileName(gameId: Long, kind: RetroAchievementsArtKind) = "${gameId}_${kind.fileSuffix}.png"
}
