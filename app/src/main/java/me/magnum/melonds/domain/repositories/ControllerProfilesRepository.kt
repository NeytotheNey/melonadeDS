package me.magnum.melonds.domain.repositories

import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.ControllerProfile
import java.util.UUID

interface ControllerProfilesRepository {
    fun observeProfiles(): StateFlow<List<ControllerProfile>>
    /** Adds [profile] at [index] of the list, or at its end without one. */
    fun addProfile(profile: ControllerProfile, index: Int? = null)
    fun updateProfile(id: UUID, configuration: ControllerConfiguration)
    fun renameProfile(id: UUID, name: String)
    fun deleteProfile(id: UUID)
}
