package me.magnum.melonds.database.migrations

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Test
import java.io.File

/** Catches a schema mismatch that Room would refuse at open, which [Migration10to11Test] checks only on a device. */
class Migration10to11SchemaTest {

    private val moduleDir = listOf(File("."), File("app")).first { File(it, "schemas").isDirectory }

    @Test
    fun theMigrationCreatesTheTableTheSchemaExpects() {
        val schema = JSONObject(File(moduleDir, "schemas/me.magnum.melonds.database.MelonDatabase/11.json").readText())
        val entities = schema.getJSONObject("database").getJSONArray("entities")
        val table = (0 until entities.length()).map { entities.getJSONObject(it) }.single { it.getString("tableName") == "libretro_game" }
        val expectedSql = table.getString("createSql").replace("\${TABLE_NAME}", "libretro_game")

        assertEquals(normalize(expectedSql), normalize(Migration10to11.CREATE_LIBRETRO_GAME))
    }

    private fun normalize(sql: String) = sql.replace(Regex("\\s+"), " ").replace("( ", "(").replace(" )", ")")
}
