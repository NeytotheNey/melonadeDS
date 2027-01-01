package me.magnum.melonds.impl.input

import android.content.ContextWrapper
import android.view.KeyEvent
import android.view.MotionEvent
import kotlinx.serialization.json.Json
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.ControllerProfile
import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.InputConfig
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.util.UUID

class InternalControllerProfilesRepositoryTest {

    @get:Rule
    val tempFolder = TemporaryFolder()

    private val filesDir by lazy { tempFolder.newFolder("files") }
    private val profilesFile by lazy { File(filesDir, "controller_profiles.json") }

    // Only filesDir is used, so the rest of the Context can stay stubbed
    private val context by lazy {
        object : ContextWrapper(null) {
            override fun getFilesDir(): File = this@InternalControllerProfilesRepositoryTest.filesDir
        }
    }

    // As the app's (AppModule.provideJson)
    private val json = Json {
        ignoreUnknownKeys = true
        explicitNulls = false
    }

    // A new one reads the file again, like after a restart
    private fun repository() = InternalControllerProfilesRepository(context, json) { _, _ -> }

    private fun InternalControllerProfilesRepository.contents() = observeProfiles().value.map { Triple(it.id, it.name, it.configuration.inputMapper) }

    private val swapped = ControllerConfiguration(
        listOf(
            InputConfig(Input.A, InputConfig.Assignment.Key(null, KeyEvent.KEYCODE_BUTTON_A)),
            InputConfig(Input.B, InputConfig.Assignment.Key(7, KeyEvent.KEYCODE_BUTTON_B), InputConfig.Assignment.Axis(null, MotionEvent.AXIS_X, InputConfig.Assignment.Axis.Direction.NEGATIVE)),
        )
    )

    private fun profile(name: String, configuration: ControllerConfiguration = swapped) = ControllerProfile(UUID.randomUUID(), name, configuration)

    @Test
    fun withoutAFileThereAreNoProfilesAndNoneIsWritten() {
        assertEquals(emptyList<ControllerProfile>(), repository().observeProfiles().value)
        assertFalse(profilesFile.exists())
    }

    @Test
    fun profilesAreSavedAndLoaded() {
        val repository = repository()
        val first = profile("Racing")
        val second = profile("Zelda \"2\"", ControllerConfiguration(emptyList()))
        repository.addProfile(first)
        repository.addProfile(second)

        assertEquals(listOf(first, second), repository.observeProfiles().value)
        val loaded = repository().observeProfiles().value
        assertEquals(listOf(first.id to first.name, second.id to second.name), loaded.map { it.id to it.name })
        assertEquals(listOf(first, second).map { it.configuration.inputMapper }, loaded.map { it.configuration.inputMapper })
    }

    @Test
    fun aChangeReachesOnlyItsProfile() {
        val repository = repository()
        val changed = profile("Changed")
        val other = profile("Other")
        repository.addProfile(changed)
        repository.addProfile(other)

        repository.updateProfile(changed.id, ControllerConfiguration(emptyList()))
        repository.renameProfile(changed.id, "Renamed")

        val (first, second) = repository.observeProfiles().value
        assertEquals("Renamed", first.name)
        assertTrue(first.configuration.inputMapper.none { it.hasKeyAssigned() })
        assertEquals(other, second)
        assertEquals(listOf("Renamed", "Other"), repository().observeProfiles().value.map { it.name })
    }

    @Test
    fun aDeletedProfileComesBackInItsPlace() {
        val repository = repository()
        val profiles = listOf(profile("1"), profile("2"), profile("3"))
        profiles.forEach { repository.addProfile(it) }

        repository.deleteProfile(profiles[1].id)
        assertEquals(listOf(profiles[0].id, profiles[2].id), repository().contents().map { it.first })

        repository.addProfile(profiles[1], index = 1)
        assertEquals(profiles, repository.observeProfiles().value)
        assertEquals(profiles.map { it.id }, repository().contents().map { it.first })
    }

    @Test
    fun aDeletedProfileComesBackToAListThatGotShorter() {
        val repository = repository()
        val profiles = listOf(profile("1"), profile("2"))
        profiles.forEach { repository.addProfile(it) }
        repository.deleteProfile(profiles[1].id)
        repository.deleteProfile(profiles[0].id)

        repository.addProfile(profiles[1], index = 1)

        assertEquals(listOf(profiles[1]), repository.observeProfiles().value)
    }

    @Test
    fun aDamagedFileIsKeptAsACopy() {
        listOf("""[{"id":"not closed""", """[{"id":"no-uuid","name":"Racing","inputMapper":[]}]""", """{"inputMapper":[]}""").forEach { damaged ->
            filesDir.listFiles()!!.forEach { it.delete() }
            profilesFile.writeText(damaged)

            val repository = repository()
            assertEquals(emptyList<ControllerProfile>(), repository.observeProfiles().value)
            val added = profile("New")
            repository.addProfile(added)

            val copy = filesDir.listFiles()!!.single { it.name.startsWith("controller_profiles.json.corrupt") }
            assertEquals(damaged, copy.readText())
            assertEquals(listOf(added.id), repository().observeProfiles().value.map { it.id })
        }
    }

    @Test
    fun anUnreadableFileIsNotSavedOver() {
        // A folder in the file's place fails like a file that can't be read
        profilesFile.mkdirs()
        File(profilesFile, "kept").writeText("kept")

        val repository = repository()
        repository.addProfile(profile("New"))

        assertEquals(1, repository.observeProfiles().value.size)
        assertEquals("kept", File(profilesFile, "kept").readText())
    }

    @Test
    fun anIdThatIsThereTwiceIsListedOnce() {
        val id = UUID.randomUUID()
        profilesFile.writeText("""[{"id":"$id","name":"1","inputMapper":[]},{"id":"$id","name":"2","inputMapper":[]}]""")

        assertEquals(listOf("1"), repository().observeProfiles().value.map { it.name })
    }
}
