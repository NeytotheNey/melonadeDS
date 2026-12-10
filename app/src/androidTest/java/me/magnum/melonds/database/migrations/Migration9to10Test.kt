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

private const val TEST_DB = "migration-9-to-10-test-db"

@RunWith(AndroidJUnit4::class)
class Migration9to10Test {

    @get:Rule
    val migrationTestHelper = MigrationTestHelper(
        InstrumentationRegistry.getInstrumentation(),
        MelonDatabase::class.java,
    )

    @Test
    fun existing_hashes_are_kept_and_the_manual_match_table_starts_empty() {
        migrationTestHelper.createDatabase(TEST_DB, 9).use { db ->
            val gameHash = ContentValues().apply {
                put("game_hash", "0123456789abcdef0123456789abcdef")
                put("game_id", 1L)
            }
            db.insert("ra_game_hash_library", SQLiteDatabase.CONFLICT_FAIL, gameHash)
        }

        migrationTestHelper.runMigrationsAndValidate(TEST_DB, 10, true, Migration9to10()).use { db ->
            db.query("SELECT * FROM ra_game_hash_library").use {
                assertEquals(1, it.count)
            }
            db.query("SELECT * FROM ra_manual_match").use {
                assertEquals(0, it.count)
            }
        }
    }
}
