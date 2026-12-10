package me.magnum.melonds.domain.repositories

import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot

/** What is known about the library's games, from local storage only; no network. */
interface RomMetadataRepository {
    /** Updated only while collected; collect it with the lifecycle so no database work runs during a game. */
    val romMetadata: StateFlow<RomMetadataSnapshot>

    /** Makes the next sync refetch games fetched over two weeks ago; their data stays until then. */
    suspend fun markMetadataForRefresh()

    fun clearDownloadedArt()
}
