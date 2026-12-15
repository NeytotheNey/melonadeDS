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
    suspend fun updateCheatsStatus(cheats: List<Cheat>)
    suspend fun addCheatFolder(folderName: String, game: Game)
    /** Returns false when the folder was already gone, so there is nothing to restore. */
    suspend fun deleteCheatFolder(folder: CheatFolder): Boolean
    suspend fun restoreCheatFolder(folder: CheatFolder, game: Game)
    suspend fun deleteImportedCheatDatabases()
    suspend fun addCheatDatabase(databaseName: String): CheatDatabase
    suspend fun addGameCheats(game: Game): Game
    suspend fun addCheat(folder: CheatFolder, cheat: Cheat)
    suspend fun addCustomCheat(folder: CheatFolder, cheatForm: CheatSubmissionForm)
    suspend fun updateCheat(cheat: Cheat)
    /** Returns false when the cheat was already gone, so there is nothing to restore. */
    suspend fun deleteCheat(cheat: Cheat): Boolean
    fun importCheats(uri: Uri)
    fun isCheatImportOngoing(): Boolean
    fun getCheatImportProgress(): Flow<CheatImportProgress>
}