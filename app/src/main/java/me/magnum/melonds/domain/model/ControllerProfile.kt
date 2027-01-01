package me.magnum.melonds.domain.model

import java.util.UUID

/** A named key mapping that games can use instead of the default one. */
data class ControllerProfile(
    val id: UUID,
    val name: String,
    val configuration: ControllerConfiguration,
)
