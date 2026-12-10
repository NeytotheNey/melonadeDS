package me.magnum.melonds.database.migrations

import androidx.room.migration.Migration
import androidx.sqlite.db.SupportSQLiteDatabase

/** Adds `ra_manual_match`, the games the user picked by hand for ROMs. */
class Migration9to10 : Migration(9, 10) {

    companion object {
        // Not private so a JVM test can hold it against the exported schema, since the migration test itself needs a device
        val CREATE_RA_MANUAL_MATCH = """
            CREATE TABLE IF NOT EXISTS `ra_manual_match` (
                `game_hash` TEXT NOT NULL,
                `game_id` INTEGER NOT NULL,
                `title` TEXT NOT NULL,
                PRIMARY KEY(`game_hash`)
            )
        """.trimIndent()
    }

    override fun migrate(db: SupportSQLiteDatabase) {
        db.execSQL(CREATE_RA_MANUAL_MATCH)
    }
}
