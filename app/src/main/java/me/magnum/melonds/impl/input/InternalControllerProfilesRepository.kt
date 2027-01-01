package me.magnum.melonds.impl.input

import android.content.Context
import android.util.Log
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.serialization.json.Json
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.ControllerProfile
import me.magnum.melonds.domain.repositories.ControllerProfilesRepository
import me.magnum.melonds.impl.backup.SettingsBackupFormat.CONTROLLER_PROFILES_FILE
import me.magnum.melonds.impl.dtos.input.ControllerProfileDto
import me.magnum.melonds.impl.roms.RomDataFile
import me.magnum.melonds.impl.roms.RomDataRead
import java.io.File
import java.util.UUID

class InternalControllerProfilesRepository(
    context: Context,
    private val json: Json,
    // Passed in by the unit test, where android.util.Log is a stub that throws
    private val logWarning: (message: String, cause: Throwable?) -> Unit = { message, cause -> Log.w("ControllerProfiles", message, cause) },
) : ControllerProfilesRepository {

    // Moves a damaged file aside, and never saves over one it couldn't read
    private val dataFile = RomDataFile(File(context.filesDir, CONTROLLER_PROFILES_FILE))
    private val profiles by lazy { MutableStateFlow(loadProfiles()) }

    override fun observeProfiles(): StateFlow<List<ControllerProfile>> = profiles.asStateFlow()

    override fun addProfile(profile: ControllerProfile, index: Int?) = changeProfiles { profiles ->
        val position = index?.coerceIn(0, profiles.size) ?: profiles.size
        profiles.toMutableList().apply { add(position, profile) }
    }

    override fun updateProfile(id: UUID, configuration: ControllerConfiguration) = changeProfiles { profiles ->
        profiles.map { if (it.id == id) it.copy(configuration = configuration) else it }
    }

    override fun renameProfile(id: UUID, name: String) = changeProfiles { profiles ->
        profiles.map { if (it.id == id) it.copy(name = name) else it }
    }

    override fun deleteProfile(id: UUID) = changeProfiles { profiles ->
        profiles.filter { it.id != id }
    }

    @Synchronized
    private fun changeProfiles(change: (List<ControllerProfile>) -> List<ControllerProfile>) {
        val newProfiles = change(profiles.value)
        profiles.value = newProfiles
        saveProfiles(newProfiles)
    }

    private fun loadProfiles(): List<ControllerProfile> {
        val result = dataFile.read(
            parse = { it.readText() },
            // The list shows each ID once, so a file with one twice must not crash it
            toModel = { text -> json.decodeFromString<List<ControllerProfileDto>>(text).map { it.toModel() }.distinctBy { it.id } },
        )
        dataFile.allowSaves()
        return when (result) {
            RomDataRead.Missing -> emptyList()
            is RomDataRead.Loaded -> result.value
            is RomDataRead.SetAside -> {
                logWarning("The key mapping profiles are damaged and were moved to ${result.movedTo.name}", result.cause)
                emptyList()
            }
            is RomDataRead.Unavailable -> {
                logWarning("Failed to read the key mapping profiles. Changes to them won't be saved", result.cause)
                emptyList()
            }
        }
    }

    private fun saveProfiles(profiles: List<ControllerProfile>) {
        try {
            val profilesJson = json.encodeToString(profiles.map { ControllerProfileDto.fromModel(it) })
            val isSaved = dataFile.save {
                it.write(profilesJson.toByteArray())
                true
            }
            if (!isSaved) {
                logWarning("The key mapping profiles weren't saved, as their file couldn't be read", null)
            }
        } catch (e: Exception) {
            logWarning("Failed to save the key mapping profiles", e)
        }
    }
}
