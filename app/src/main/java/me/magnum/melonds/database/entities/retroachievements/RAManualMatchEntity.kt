package me.magnum.melonds.database.entities.retroachievements

import androidx.room.ColumnInfo
import androidx.room.Entity
import androidx.room.PrimaryKey

/** A game the user picked for a ROM hash, for the library only; RetroAchievements itself still gets the ROM's own hash. */
@Entity(tableName = "ra_manual_match")
data class RAManualMatchEntity(
    @PrimaryKey @ColumnInfo(name = "game_hash") val gameHash: String,
    @ColumnInfo(name = "game_id") val gameId: Long,
    // ra_game only has a title for games opened with a login, so the picked one is kept here
    @ColumnInfo(name = "title") val title: String,
)
