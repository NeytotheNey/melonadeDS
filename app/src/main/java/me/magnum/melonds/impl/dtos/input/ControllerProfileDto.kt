package me.magnum.melonds.impl.dtos.input

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import me.magnum.melonds.domain.model.ControllerProfile
import java.util.UUID

@Serializable
data class ControllerProfileDto(
    @SerialName("id") val id: String,
    @SerialName("name") val name: String,
    @SerialName("inputMapper") val inputMapper: List<InputConfigDto>,
) {

    companion object {
        fun fromModel(profile: ControllerProfile): ControllerProfileDto {
            return ControllerProfileDto(
                id = profile.id.toString(),
                name = profile.name,
                inputMapper = ControllerConfigurationDto.fromControllerConfiguration(profile.configuration).inputMapper,
            )
        }
    }

    fun toModel(): ControllerProfile {
        return ControllerProfile(
            id = UUID.fromString(id),
            name = name,
            configuration = ControllerConfigurationDto(inputMapper).toControllerConfiguration(),
        )
    }
}
