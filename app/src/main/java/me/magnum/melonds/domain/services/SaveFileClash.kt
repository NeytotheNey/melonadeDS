package me.magnum.melonds.domain.services

import me.magnum.melonds.domain.model.rom.RomSystem

/** A DS and a GBA ROM with one base name in one save folder would share one .sav, so neither may start until one is renamed. */
object SaveFileClash {

    /** What the rule needs of a ROM; [saveDirectory] is null when it can't be worked out. */
    data class SaveFileUser(val fileName: String, val system: RomSystem, val saveDirectory: String?)

    /** Whether the two files get the same .sav name, which the save folder may treat without case. */
    fun hasSameSaveName(fileName: String, otherFileName: String): Boolean {
        return saveBaseName(fileName).equals(saveBaseName(otherFileName), ignoreCase = true)
    }

    /** The ROM of the other system that would use the same .sav as [game], or null if there is none. */
    fun findClash(game: SaveFileUser, others: List<SaveFileUser>): SaveFileUser? {
        val saveDirectory = game.saveDirectory ?: return null
        return others.firstOrNull { other ->
            other.system != game.system && other.saveDirectory == saveDirectory && hasSameSaveName(game.fileName, other.fileName)
        }
    }

    // The name SramProvider gives the .sav, without its extension
    private fun saveBaseName(fileName: String): String {
        return fileName.substringBeforeLast('.')
    }
}
