package me.magnum.melonds.ui.emulator

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.ControllerProfile
import me.magnum.melonds.domain.repositories.ControllerProfilesRepository
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertSame
import org.junit.Test
import java.util.UUID

class SessionInputMappingTest {

    private class FakeProfiles : ControllerProfilesRepository {
        val profiles = MutableStateFlow<List<ControllerProfile>>(emptyList())
        var timesRead = 0

        override fun observeProfiles() = profiles.also { timesRead++ }
        override fun addProfile(profile: ControllerProfile, index: Int?) = profiles.update { it + profile }
        override fun updateProfile(id: UUID, configuration: ControllerConfiguration) = profiles.update { all ->
            all.map { if (it.id == id) it.copy(configuration = configuration) else it }
        }
        override fun renameProfile(id: UUID, name: String) = Unit
        override fun deleteProfile(id: UUID) = profiles.update { all -> all.filter { it.id != id } }
    }

    private fun configuration() = ControllerConfiguration(emptyList())
    private fun profile() = ControllerProfile(UUID.randomUUID(), "Racing", configuration())

    private val default = MutableStateFlow(configuration())
    private val repository = FakeProfiles()
    private val scope = CoroutineScope(Job() + Dispatchers.Unconfined)
    private val mapping by lazy { SessionInputMapping(default, repository, scope) }

    private fun assertUses(configuration: ControllerConfiguration) = assertSame(configuration, mapping.controllerConfiguration.value)

    @After
    fun tearDown() = scope.cancel()

    @Test
    fun withoutAProfileItFollowsTheDefaultMapping() {
        assertUses(default.value)

        default.value = configuration()

        assertUses(default.value)
        // Nobody who ignores the profiles waits for their file
        assertEquals(0, repository.timesRead)
    }

    @Test
    fun aGameUsesItsProfileAndTheNextOneDoesNotKeepIt() {
        val profile = profile()
        repository.addProfile(profile)

        mapping.setRomProfileId(profile.id)
        assertUses(profile.configuration)

        // As for the firmware, or for a second game without a profile
        mapping.reset()
        assertUses(default.value)
    }

    @Test
    fun editsReachTheRunningGame() {
        val profile = profile()
        val other = profile()
        repository.addProfile(profile)
        repository.addProfile(other)
        mapping.setRomProfileId(profile.id)

        val edited = configuration()
        repository.updateProfile(profile.id, edited)
        assertUses(edited)

        default.value = configuration()
        repository.updateProfile(other.id, configuration())
        assertUses(edited)
    }

    @Test
    fun aDeletedProfileFallsBackToTheDefaultMappingUntilItIsBack() {
        val profile = profile()
        repository.addProfile(profile)
        mapping.setRomProfileId(profile.id)

        repository.deleteProfile(profile.id)
        assertUses(default.value)
        default.value = configuration()
        assertUses(default.value)

        repository.addProfile(profile)
        assertUses(profile.configuration)
    }
}
