package me.magnum.rcheevosapi.model

import kotlinx.serialization.Serializable

/** One game of a console's list from `API_GetGameList`; serializable so the app can keep the list on disk. */
@Serializable
data class RAGameListEntry(
    val gameId: Long,
    val title: String,
    val consoleId: Int,
    val imageIcon: String?,
)
