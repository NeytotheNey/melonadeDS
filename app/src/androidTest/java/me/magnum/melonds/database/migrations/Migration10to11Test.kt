package me.magnum.melonds.database.migrations

import android.content.ContentValues
import android.database.sqlite.SQLiteDatabase
import androidx.room.testing.MigrationTestHelper
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import me.magnum.melonds.database.MelonDatabase
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

private const val TEST_DB = "migration-10-to-11-test-db"

@RunWith(AndroidJUnit4::class)
class Migration10to11Test {

    @get:Rule
    val migrationTestHelper = MigrationTestHelper(
        InstrumentationRegistry.getInstrumentation(),
        MelonDatabase::class.java,
    )

    @Test
    fun existing_hashes_are_kept_and_the_libretro_table_starts_empty() {
        migrationTestHelper.createDatabase(TEST_DB, 10).use { db ->
            val gameHash = ContentValues().apply {
                put("game_hash", "0123456789abcdef0123456789abcdef")
                put("game_id", 1L)
            }
            db.insert("ra_game_hash_library", SQLiteDatabase.CONFLICT_FAIL, gameHash)
        }

        migrationTestHelper.runMigrationsAndValidate(TEST_DB, 11, true, Migration10to11()).use { db ->
            db.query("SELECT * FROM ra_game_hash_library").use {
                assertEquals(1, it.count)
            }
            db.query("SELECT * FROM libretro_game").use {
                assertEquals(0, it.count)
            }
        }
    }
}
