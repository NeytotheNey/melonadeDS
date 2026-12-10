package me.magnum.rcheevosapi.model

/** What the Web API knows about a game, with anything RetroAchievements left blank (or only a placeholder image for) as null. */
data class RAGameDetails(
    val id: RAGameId,
    val title: String,
    val publisher: String?,
    val developer: String?,
    val genre: String?,
    val released: String?,
    val releasedGranularity: String?,
    val imageIcon: String?,
    val imageTitle: String?,
    val imageIngame: String?,
    val imageBoxArt: String?,
)
