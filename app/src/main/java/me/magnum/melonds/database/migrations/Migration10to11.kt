package me.magnum.melonds.database.migrations

import androidx.room.migration.Migration
import androidx.sqlite.db.SupportSQLiteDatabase

/** Adds `libretro_game`, what libretro's database says about each ROM. */
class Migration10to11 : Migration(10, 11) {

    companion object {
        // Not private so a JVM test can hold it against the exported schema, since the migration test itself needs a device
        val CREATE_LIBRETRO_GAME = """
            CREATE TABLE IF NOT EXISTS `libretro_game` (
                `rom_hash` TEXT NOT NULL,
                `name` TEXT,
                `developer` TEXT,
                `publisher` TEXT,
                `genre` TEXT,
                `released` TEXT,
                `released_granularity` TEXT,
                `description` TEXT,
                `crc32` TEXT,
                `matched_at` INTEGER NOT NULL,
                `box_art_missing_at` INTEGER,
                `title_missing_at` INTEGER,
                PRIMARY KEY(`rom_hash`)
            )
        """.trimIndent()
    }

    override fun migrate(db: SupportSQLiteDatabase) {
        db.execSQL(CREATE_LIBRETRO_GAME)
    }
}
