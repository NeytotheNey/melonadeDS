package me.magnum.rcheevosapi.dto

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
internal data class GameListEntryDto(
    @SerialName("ID")
    val id: Long? = null,
    @SerialName("Title")
    val title: String? = null,
    @SerialName("ImageIcon")
    val imageIcon: String? = null,
)
