package me.magnum.melonds.impl.libretro

import me.magnum.melonds.impl.image.ArtFileStore
import java.io.File
import java.math.BigInteger
import java.security.MessageDigest

/** The images that libretro's thumbnail repository has of a game, in the order a tile prefers them. */
enum class LibretroArtKind(val folder: String, val fileSuffix: String) {
    BOX_ART("Named_Boxarts", "box_art"),
    TITLE("Named_Titles", "title"),
}

data class LibretroArt(val kind: LibretroArtKind, val file: File)

/** The art from libretro, one file per game name and kind; it is named by the name's hash, which is safe whatever the name holds. */
class LibretroArtStore(getRootDir: () -> File?) : ArtFileStore(getRootDir) {

    fun exists(name: String, kind: LibretroArtKind): Boolean {
        return fileFor(fileName(name, kind))?.isFile == true
    }

    /** The best art for each of [names] that has any, looking through the folder once. */
    fun findArt(names: Collection<String>): Map<String, LibretroArt> {
        val fileNames = listFileNames()
        if (fileNames.isEmpty()) {
            return emptyMap()
        }
        return names.distinct().mapNotNull { name ->
            val kind = LibretroArtKind.entries.firstOrNull { fileName(name, it) in fileNames } ?: return@mapNotNull null
            fileFor(fileName(name, kind))?.let { name to LibretroArt(kind, it) }
        }.toMap()
    }

    fun save(name: String, kind: LibretroArtKind, bytes: ByteArray, expectedClearCount: Int = clearCount): SaveResult {
        return saveFile(fileName(name, kind), bytes, expectedClearCount)
    }

    private fun fileName(name: String, kind: LibretroArtKind): String {
        val hash = BigInteger(1, MessageDigest.getInstance("MD5").digest(name.toByteArray())).toString(16).padStart(32, '0')
        return "${hash}_${kind.fileSuffix}.png"
    }
}
