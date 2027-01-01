package me.magnum.melonds.ui.emulator

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.stateIn
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.repositories.ControllerProfilesRepository
import java.util.UUID

/** The key mapping of an emulator session. */
@OptIn(ExperimentalCoroutinesApi::class)
class SessionInputMapping(
    defaultConfiguration: StateFlow<ControllerConfiguration>,
    controllerProfilesRepository: ControllerProfilesRepository,
    viewModelScope: CoroutineScope,
) {

    // The running ROM's own profile, or null for the default mapping; Game settings can change it mid-session
    private val romProfileId = MutableStateFlow<UUID?>(null)

    /** The mapping of the running ROM's profile, or the default one while it has none or the profile doesn't exist. */
    val controllerConfiguration: StateFlow<ControllerConfiguration> = romProfileId.flatMapLatest { profileId ->
        if (profileId == null) {
            defaultConfiguration
        } else {
            combine(controllerProfilesRepository.observeProfiles(), defaultConfiguration) { profiles, default ->
                profiles.firstOrNull { it.id == profileId }?.configuration ?: default
            }
        }
    }.stateIn(viewModelScope, SharingStarted.Eagerly, defaultConfiguration.value)

    /** A ROM starts, or Game settings changed the running one's own profile. */
    fun setRomProfileId(profileId: UUID?) {
        romProfileId.value = profileId
    }

    /** A new session starts with the default mapping. */
    fun reset() {
        romProfileId.value = null
    }
}
