package me.magnum.melonds.domain.services

import me.magnum.melonds.domain.model.rom.RomSystem
import java.util.Date

/** A DS and a GBA ROM with one base name in one save folder would share one .sav; the one played first keeps it. */
object SaveFileClash {

    /** What the rule needs of a ROM; [saveDirectory] is null when it can't be worked out. */
    data class SaveFileUser(val fileName: String, val system: RomSystem, val lastPlayed: Date?, val saveDirectory: String?)

    /** Whether the two files get the same .sav name, which the save folder may treat without case. */
    fun hasSameSaveName(fileName: String, otherFileName: String): Boolean {
        return saveBaseName(fileName).equals(saveBaseName(otherFileName), ignoreCase = true)
    }

    /** The ROM of the other system that keeps the .sav [game] would use, or null if [game] may use it. */
    fun findOwner(game: SaveFileUser, others: List<SaveFileUser>): SaveFileUser? {
        val saveDirectory = game.saveDirectory ?: return null
        return others.firstOrNull { other ->
            other.system != game.system && other.saveDirectory == saveDirectory && hasSameSaveName(game.fileName, other.fileName) && wasPlayedFirst(other, game)
        }
    }

    // The name SramProvider gives the .sav, without its extension
    private fun saveBaseName(fileName: String): String {
        return fileName.substringBeforeLast('.')
    }

    // A game never played keeps the .sav from nobody; of two played games, the earlier one keeps it
    private fun wasPlayedFirst(other: SaveFileUser, game: SaveFileUser): Boolean {
        val otherPlayed = other.lastPlayed ?: return false
        val gamePlayed = game.lastPlayed ?: return true
        return otherPlayed.before(gamePlayed)
    }
}
