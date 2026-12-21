package me.magnum.melonds.domain.model.rom

import java.util.concurrent.ConcurrentHashMap

/** What is known about the library's games, held in memory so a tile only does a map lookup. */
class RomMetadataSnapshot(
    private val metadataByGameHash: Map<String, RomLibraryMetadata>,
    private val unmatchedRomHashes: Set<String> = emptySet(),
) {

    fun metadataFor(rom: Rom): RomLibraryMetadata {
        return metadataFor(rom.retroAchievementsHash, rom.developerName)
    }

    // Read during composition and by view models; ConcurrentMap.getOrPut keeps the first instance stored, so every thread gets the same one
    private val resultByGame = ConcurrentHashMap<Pair<String, String>, RomLibraryMetadata>()

    /** The same instance for the same game while this snapshot lives, so a tile that takes it can skip recomposition. */
    fun metadataFor(gameHash: String, bannerPublisher: String): RomLibraryMetadata {
        return resultByGame.getOrPut(gameHash to bannerPublisher) {
            val banner = RomLibraryMetadata.fromBanner(bannerPublisher)
            val known = metadataByGameHash[gameHash]
            when {
                known == null -> banner
                known.publisher != null -> known
                else -> known.copy(publisher = banner.publisher)
            }
        }
    }

    /** True when RetroAchievements has no entry for this ROM; false says nothing if the hash library isn't loaded. */
    fun isUnmatched(rom: Rom): Boolean {
        return isUnmatched(rom.retroAchievementsHash)
    }

    fun isUnmatched(gameHash: String): Boolean {
        return gameHash in unmatchedRomHashes
    }

    companion object {
        val EMPTY = RomMetadataSnapshot(emptyMap())
    }
}
