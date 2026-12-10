package me.magnum.melonds.database.daos

import androidx.room.Dao
import androidx.room.Query
import androidx.room.Upsert
import kotlinx.coroutines.flow.Flow
import me.magnum.melonds.database.entities.retroachievements.RAGameAchievementCounts
import me.magnum.melonds.database.entities.retroachievements.RAGameEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameHashEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameMetadataEntity

@Dao
interface RAGameMetadataDao {

    @Query("SELECT * FROM ra_game_metadata")
    suspend fun getAllMetadata(): List<RAGameMetadataEntity>

    @Upsert
    suspend fun upsertMetadata(metadata: RAGameMetadataEntity)

    /** Makes the next sync refetch games fetched at or before [fetchedBefore]; rows keep their data. */
    @Query("UPDATE ra_game_metadata SET fetch_status = ${RAGameMetadataEntity.STATUS_FAILED} WHERE fetched_at <= :fetchedBefore")
    suspend fun markForRefetch(fetchedBefore: Long)

    /** Only the hashes that lead somewhere, since the library holds every RetroAchievements hash. */
    @Query("SELECT * FROM ra_game_hash_library WHERE game_id IN (SELECT game_id FROM ra_game UNION SELECT game_id FROM ra_game_metadata)")
    suspend fun getHashesOfKnownGames(): List<RAGameHashEntity>

    // Rich presence scripts are of no use to a card and can be long
    @Query("SELECT game_id, NULL AS rich_presence_patch, title, icon FROM ra_game")
    suspend fun getGamesWithoutRichPresence(): List<RAGameEntity>

    /** One row per game with achievements in the cache; user data is known only once fetched for the game. */
    @Query(
        """
        SELECT a.game_id AS game_id,
            COUNT(*) AS total,
            (SELECT COUNT(DISTINCT u.achievement_id) FROM ra_user_achievement u WHERE u.game_id = a.game_id AND u.is_unlocked = 1) AS earned,
            EXISTS(
                SELECT 1 FROM ra_game_set_metadata m
                WHERE m.game_id = a.game_id AND (m.last_user_data_updated IS NOT NULL OR m.last_hardcore_user_data_updated IS NOT NULL)
            ) AS is_user_data_known
        FROM ra_achievement a
        GROUP BY a.game_id
        """
    )
    suspend fun getAchievementCounts(): List<RAGameAchievementCounts>

    @Query("SELECT EXISTS(SELECT 1 FROM ra_game_hash_library)")
    suspend fun hasHashLibrary(): Boolean

    /** The [gameHashes] found in the hash library; keep under SQLite's 999 parameter limit. */
    @Query("SELECT game_hash FROM ra_game_hash_library WHERE game_hash IN (:gameHashes)")
    suspend fun findHashesInLibrary(gameHashes: List<String>): List<String>

    /** Emits when a table the metadata snapshot reads is written; the value is meaningless. */
    @Query("SELECT EXISTS(SELECT 1 FROM ra_game_metadata) + EXISTS(SELECT 1 FROM ra_game) + EXISTS(SELECT 1 FROM ra_achievement) + EXISTS(SELECT 1 FROM ra_game_hash_library)")
    fun observeSourceTables(): Flow<Long>
}
