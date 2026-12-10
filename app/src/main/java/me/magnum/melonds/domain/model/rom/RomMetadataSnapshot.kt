package me.magnum.melonds.domain.model.rom

/** What is known about the library's games, held in memory so a tile only does a map lookup. */
class RomMetadataSnapshot(
    private val metadataByGameHash: Map<String, RomLibraryMetadata>,
    private val unmatchedRomHashes: Set<String> = emptySet(),
) {

    fun metadataFor(rom: Rom): RomLibraryMetadata {
        return metadataFor(rom.retroAchievementsHash, rom.developerName)
    }

    fun metadataFor(gameHash: String, bannerPublisher: String): RomLibraryMetadata {
        val banner = RomLibraryMetadata.fromBanner(bannerPublisher)
        val known = metadataByGameHash[gameHash] ?: return banner
        return if (known.publisher != null) known else known.copy(publisher = banner.publisher)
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
