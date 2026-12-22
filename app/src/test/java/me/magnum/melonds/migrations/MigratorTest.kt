package me.magnum.melonds.migrations

import android.content.ContextWrapper
import com.google.gson.Gson
import kotlinx.serialization.json.Json
import me.magnum.melonds.impl.FakeSharedPreferences
import me.magnum.melonds.migrations.helper.GenericJsonArrayMigrationHelper
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class MigratorTest {

    private companion object {
        const val CURRENT_VERSION = 42L

        const val LAYOUTS = """[{"id":"9f2d3883-6933-436f-bc1e-5c33da9fedd9","layoutVariants":[{"layout":{"mainScreenLayoutDto":{"backgroundMode":"FIT_CENTER","components":[{"alpha":1.0,"component":"TOP_SCREEN","onTop":false,"rect":{"height":1080,"width":1920,"x":0,"y":0},"spacing":0.0}]},"secondaryScreenLayoutDto":{"backgroundMode":"FIT_CENTER"}},"variant":{"displays":{"mainScreenDisplay":{"height":1080,"id":0,"type":"BUILT_IN","width":1920}},"folds":[],"insets":{"bottom":0,"left":0,"right":0,"top":0},"orientation":"LANDSCAPE","uiSize":{"x":1920,"y":1080}}}],"name":"My Layout","opacity":50,"orientation":"FOLLOW_SYSTEM","type":"CUSTOM","useCustomOpacity":false}]"""

        const val CONTROLLER_CONFIG = """{"inputMapper":[{"input":"A","assignment":{"type":"key","keyCode":96}},{"input":"LEFT","assignment":{"type":"axis","axisCode":15,"direction":"NEGATIVE"},"altAssignment":{"type":"axis","axisCode":0,"direction":"NEGATIVE"}},{"input":"HINGE","assignment":{"type":"none"}}]}"""
    }

    @get:Rule
    val tempFolder = TemporaryFolder()

    private val filesDir by lazy { tempFolder.newFolder("files") }

    // Only filesDir is used, so the rest of the Context can stay stubbed
    private val context by lazy {
        object : ContextWrapper(null) {
            override fun getFilesDir(): File = this@MigratorTest.filesDir
        }
    }

    /** Runs the two migrations that emptied current-format files, and checks that they left the files alone. */
    private fun assertFilesUnchangedAfterStart(preferences: FakeSharedPreferences) {
        val layoutsFile = File(filesDir, "layouts.json").apply { writeText(LAYOUTS) }
        val controllerFile = File(filesDir, "controller_config.json").apply { writeText(CONTROLLER_CONFIG) }

        Migrator(context, preferences, getCurrentVersion = { CURRENT_VERSION }).apply {
            registerMigration(Migration25to26(GenericJsonArrayMigrationHelper(context, Gson()) { _, _ -> }))
            registerMigration(Migration33to34(context, Json { ignoreUnknownKeys = true; explicitNulls = false }))
        }.performMigrations()

        assertArrayEquals(LAYOUTS.toByteArray(), layoutsFile.readBytes())
        assertArrayEquals(CONTROLLER_CONFIG.toByteArray(), controllerFile.readBytes())
    }

    @Test
    fun aMissingLastVersionRunsNoMigrationAndIsSetToTheCurrentVersion() {
        val preferences = FakeSharedPreferences()

        assertFilesUnchangedAfterStart(preferences)

        assertEquals(CURRENT_VERSION, preferences.all["last_version"])
    }

    @Test
    fun aCurrentOrHigherLastVersionRunsNoMigrationAndIsKept() {
        for (lastVersion in listOf(CURRENT_VERSION, CURRENT_VERSION + 1)) {
            val preferences = FakeSharedPreferences(mapOf("last_version" to lastVersion))

            assertFilesUnchangedAfterStart(preferences)

            assertEquals(lastVersion, preferences.all["last_version"])
        }
    }

    @Test
    fun anOlderLastVersionRunsOnlyTheMigrationsFromItAndIsSetToTheCurrentVersion() {
        val preferences = FakeSharedPreferences(mapOf("last_version" to 33L))
        val ran = mutableListOf<Int>()
        fun migration(from: Int, to: Int) = object : Migration {
            override val from = from
            override val to = to
            override fun migrate() {
                ran += from
            }
        }

        Migrator(context, preferences, getCurrentVersion = { CURRENT_VERSION }).apply {
            registerMigration(migration(41, 42))
            registerMigration(migration(25, 26))
            registerMigration(migration(33, 34))
            registerMigration(migration(42, 43))
        }.performMigrations()

        assertEquals(listOf(33, 41), ran)
        assertEquals(CURRENT_VERSION, preferences.all["last_version"])
    }
}
