package me.magnum.melonds.database.daos

import androidx.room.Dao
import androidx.room.Query
import androidx.room.Upsert
import kotlinx.coroutines.flow.Flow
import me.magnum.melonds.database.entities.libretro.LibretroGameEntity

@Dao
interface LibretroGameDao {

    @Query("SELECT * FROM libretro_game")
    suspend fun getAll(): List<LibretroGameEntity>

    @Upsert
    suspend fun upsert(games: List<LibretroGameEntity>)

    @Query("UPDATE libretro_game SET box_art_missing_at = :missingAt WHERE name = :name")
    suspend fun markBoxArtMissing(name: String, missingAt: Long)

    @Query("UPDATE libretro_game SET title_missing_at = :missingAt WHERE name = :name")
    suspend fun markTitleMissing(name: String, missingAt: Long)

    /** Makes the next sync match ROMs again and ask for missing images again, where the last try was at or before [triedBefore]. */
    @Query(
        """
        UPDATE libretro_game SET
            matched_at = CASE WHEN matched_at <= :triedBefore THEN ${LibretroGameEntity.MATCH_DUE} ELSE matched_at END,
            box_art_missing_at = CASE WHEN box_art_missing_at <= :triedBefore THEN NULL ELSE box_art_missing_at END,
            title_missing_at = CASE WHEN title_missing_at <= :triedBefore THEN NULL ELSE title_missing_at END
        """
    )
    suspend fun markForRefresh(triedBefore: Long)

    /** Emits when the table is written; the value is meaningless. */
    @Query("SELECT EXISTS(SELECT 1 FROM libretro_game)")
    fun observeTable(): Flow<Boolean>
}
