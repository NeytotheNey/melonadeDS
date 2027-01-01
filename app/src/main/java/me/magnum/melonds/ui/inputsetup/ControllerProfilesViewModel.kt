package me.magnum.melonds.ui.inputsetup

import androidx.lifecycle.ViewModel
import dagger.hilt.android.lifecycle.HiltViewModel
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.ControllerProfile
import me.magnum.melonds.domain.repositories.ControllerProfilesRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import java.util.UUID
import javax.inject.Inject

@HiltViewModel
class ControllerProfilesViewModel @Inject constructor(
    private val controllerProfilesRepository: ControllerProfilesRepository,
    private val settingsRepository: SettingsRepository,
) : ViewModel() {

    val profiles = controllerProfilesRepository.observeProfiles()

    /** Adds a copy of the default mapping and returns its ID. */
    fun createProfile(name: String): UUID = addProfile(name, settingsRepository.getControllerConfiguration())

    fun duplicateProfile(profile: ControllerProfile, name: String) {
        addProfile(name, profile.configuration)
    }

    fun renameProfile(profile: ControllerProfile, name: String) {
        controllerProfilesRepository.renameProfile(profile.id, name.trim())
    }

    fun deleteProfile(profile: ControllerProfile) {
        controllerProfilesRepository.deleteProfile(profile.id)
    }

    /** Puts a deleted [profile] back at [index], with the ID that games still have. */
    fun undoDelete(profile: ControllerProfile, index: Int) {
        controllerProfilesRepository.addProfile(profile, index)
    }

    private fun addProfile(name: String, configuration: ControllerConfiguration): UUID {
        val profile = ControllerProfile(UUID.randomUUID(), name.trim(), configuration)
        controllerProfilesRepository.addProfile(profile)
        return profile.id
    }
}
