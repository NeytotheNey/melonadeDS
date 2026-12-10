package me.magnum.melonds.database.entities.retroachievements

import androidx.room.ColumnInfo
import androidx.room.Entity
import androidx.room.PrimaryKey

/** What `API_GetGame` said about a game, kept so each game costs one call; [fetchStatus] marks misses. */
@Entity(tableName = "ra_game_metadata")
data class RAGameMetadataEntity(
    @PrimaryKey @ColumnInfo(name = "game_id") val gameId: Long,
    @ColumnInfo(name = "publisher") val publisher: String?,
    @ColumnInfo(name = "developer") val developer: String?,
    @ColumnInfo(name = "genre") val genre: String?,
    @ColumnInfo(name = "released") val released: String?,
    @ColumnInfo(name = "released_granularity") val releasedGranularity: String?,
    @ColumnInfo(name = "image_box_art") val imageBoxArt: String?,
    @ColumnInfo(name = "image_title") val imageTitle: String?,
    @ColumnInfo(name = "image_ingame") val imageIngame: String?,
    @ColumnInfo(name = "image_icon") val imageIcon: String?,
    @ColumnInfo(name = "fetched_at") val fetchedAt: Long,
    @ColumnInfo(name = "fetch_status") val fetchStatus: Int,
) {

    companion object {
        const val STATUS_OK = 0
        const val STATUS_NOT_FOUND = 1
        // Retried on the next sync; such a row can still hold the data of an earlier fetch.
        const val STATUS_FAILED = 2
    }
}
