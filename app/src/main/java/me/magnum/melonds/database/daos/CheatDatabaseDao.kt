package me.magnum.melonds.database.daos

import androidx.room.Dao
import androidx.room.Insert
import androidx.room.Query
import me.magnum.melonds.database.entities.CheatDatabaseEntity

@Dao
interface CheatDatabaseDao {
    @Insert
    suspend fun insertCheatDatabase(database: CheatDatabaseEntity): Long

    @Query("SELECT id FROM cheat_database WHERE id <> ${CheatDatabaseEntity.CUSTOM_CHEATS_DATABASE_ID}")
    suspend fun getImportedCheatDatabaseIds(): List<Long>

    @Query("DELETE FROM cheat_database WHERE id <> ${CheatDatabaseEntity.CUSTOM_CHEATS_DATABASE_ID} AND id NOT IN (:keptDatabaseIds)")
    suspend fun deleteImportedCheatDatabases(keptDatabaseIds: List<Long>): Int

    @Query("UPDATE cheat_database SET name = :name WHERE id = :databaseId")
    suspend fun renameCheatDatabase(databaseId: Long, name: String)
}