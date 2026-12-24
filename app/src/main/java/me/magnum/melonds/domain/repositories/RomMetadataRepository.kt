package me.magnum.melonds.domain.repositories

import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.rcheevosapi.model.RAGameListEntry

/** What is known about the library's games, from local storage only; no network. */
interface RomMetadataRepository {
    /** Updated only while collected; collect it with the lifecycle so no database work runs during a game. */
    val romMetadata: StateFlow<RomMetadataSnapshot>

    /** Makes the next sync refetch games fetched over two weeks ago, from every source; their data stays until then. */
    suspend fun markMetadataForRefresh()

    fun clearDownloadedArt()

    /** Shows [game] for the ROM with [romHash] in the library only; RetroAchievements still gets the ROM's own hash. */
    suspend fun setManualMatch(romHash: String, game: RAGameListEntry)

    /** Returns the ROM to matching by hash and deletes the picked game's art if no other ROM shows that game. */
    suspend fun removeManualMatch(romHash: String)
}
