package me.magnum.melonds.database.daos

import androidx.room.Dao
import androidx.room.Insert
import androidx.room.Query
import me.magnum.melonds.database.entities.CheatDatabaseEntity
import me.magnum.melonds.database.entities.CheatFolderEntity

@Dao
interface CheatFolderDao {
    @Insert
    suspend fun insertCheatFolder(cheatFolder: CheatFolderEntity): Long

    @Insert
    suspend fun insertCheatFolders(cheatFolders: List<CheatFolderEntity>): List<Long>

    /** Returns the number of folders deleted, 0 when it was already gone. */
    @Query("DELETE FROM cheat_folder WHERE id = :folderId")
    suspend fun deleteCheatFolder(folderId: Long): Int

    /** Deletes the folders that hold imported cheats and no custom or kept cheat, with their cheats; a user's empty folder stays. */
    @Query(
        "DELETE FROM cheat_folder WHERE id IN (SELECT cheat_folder_id FROM cheat WHERE cheat_database_id <> ${CheatDatabaseEntity.CUSTOM_CHEATS_DATABASE_ID} AND cheat_database_id NOT IN (:keptDatabaseIds)) " +
            "AND id NOT IN (SELECT cheat_folder_id FROM cheat WHERE cheat_database_id = ${CheatDatabaseEntity.CUSTOM_CHEATS_DATABASE_ID} OR cheat_database_id IN (:keptDatabaseIds))"
    )
    suspend fun deleteImportedFolders(keptDatabaseIds: List<Long>)
}