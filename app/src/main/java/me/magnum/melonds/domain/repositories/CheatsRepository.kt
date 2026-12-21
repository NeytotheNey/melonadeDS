package me.magnum.melonds.domain.repositories

import android.net.Uri
import kotlinx.coroutines.flow.Flow
import me.magnum.melonds.domain.model.Cheat
import me.magnum.melonds.domain.model.CheatDatabase
import me.magnum.melonds.domain.model.CheatFolder
import me.magnum.melonds.domain.model.CheatImportProgress
import me.magnum.melonds.domain.model.Game
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.ui.cheats.model.CheatSubmissionForm

interface CheatsRepository {
    suspend fun getGames(): List<Game>
    suspend fun findGameForRom(romInfo: RomInfo): Game?
    fun getAllGameCheats(game: Game): Flow<List<CheatFolder>>
    fun getFolderCheats(folder: CheatFolder): Flow<List<Cheat>>
    suspend fun getRomEnabledCheats(romInfo: RomInfo): List<Cheat>
    /** Waits for a change in progress first, such as the delete of a large database, so not for a game's start. */
    suspend fun getRomEnabledCheatsAfterChanges(romInfo: RomInfo): List<Cheat>
    suspend fun updateCheatsStatus(cheats: List<Cheat>)
    suspend fun addCheatFolder(folderName: String, game: Game)
    /** Returns the folder as it was deleted, with its cheats, or null when it was already gone, so there is nothing to restore. */
    suspend fun deleteCheatFolder(folder: CheatFolder): CheatFolder?
    /** Returns the restored folder's new ID, or null when [game] has none. */
    suspend fun restoreCheatFolder(folder: CheatFolder, game: Game): Long?
    suspend fun getImportedCheatDatabaseIds(): List<Long>
    /** Deletes the imported databases but those in [keptDatabaseIds], with their cheats; returns how many databases were deleted. */
    suspend fun deleteImportedCheatDatabases(keptDatabaseIds: List<Long> = emptyList()): Int
    /** Deletes the other imported databases and gives [databaseId] the name [databaseName], in one transaction. */
    suspend fun replaceImportedCheatDatabases(databaseId: Long, databaseName: String)
    suspend fun addCheatDatabase(databaseName: String): CheatDatabase
    suspend fun addGameCheats(game: Game): Game
    /** Returns the new cheat's ID. */
    suspend fun addCheat(folder: CheatFolder, cheat: Cheat): Long
    suspend fun addCustomCheat(folder: CheatFolder, cheatForm: CheatSubmissionForm)
    suspend fun updateCheat(cheat: Cheat)
    /** Returns false when the cheat was already gone, so there is nothing to restore. */
    suspend fun deleteCheat(cheat: Cheat): Boolean
    fun importCheats(uri: Uri)
    fun isCheatImportOngoing(): Boolean
    fun getCheatImportProgress(): Flow<CheatImportProgress>
}