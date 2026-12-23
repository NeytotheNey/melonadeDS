package me.magnum.melonds.database.entities.libretro

import androidx.room.ColumnInfo
import androidx.room.Entity
import androidx.room.PrimaryKey

/** What libretro's database says about the ROM with [romHash], kept so each ROM is matched once; a null [name] means that no game matched. */
@Entity(tableName = "libretro_game")
data class LibretroGameEntity(
    @PrimaryKey @ColumnInfo(name = "rom_hash") val romHash: String,
    /** The No-Intro name, which the art is stored under. */
    @ColumnInfo(name = "name") val name: String?,
    @ColumnInfo(name = "developer") val developer: String? = null,
    @ColumnInfo(name = "publisher") val publisher: String? = null,
    @ColumnInfo(name = "genre") val genre: String? = null,
    @ColumnInfo(name = "released") val released: String? = null,
    @ColumnInfo(name = "released_granularity") val releasedGranularity: String? = null,
    @ColumnInfo(name = "description") val description: String? = null,
    /** Null unless matching had to read the whole ROM, which it then never does again. */
    @ColumnInfo(name = "crc32") val crc32: String? = null,
    /** [MATCH_DUE] makes the next sync match the ROM again; the row keeps its data until then. */
    @ColumnInfo(name = "matched_at") val matchedAt: Long,
    @ColumnInfo(name = "box_art_missing_at") val boxArtMissingAt: Long? = null,
    @ColumnInfo(name = "title_missing_at") val titleMissingAt: Long? = null,
) {

    companion object {
        const val MATCH_DUE = 0L
    }
}
