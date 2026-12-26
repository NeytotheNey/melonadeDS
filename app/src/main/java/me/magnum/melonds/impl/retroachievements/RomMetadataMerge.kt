package me.magnum.melonds.impl.retroachievements

import me.magnum.melonds.database.entities.libretro.LibretroGameEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameAchievementCounts
import me.magnum.melonds.database.entities.retroachievements.RAGameEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameHashEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameMetadataEntity
import me.magnum.melonds.database.entities.retroachievements.RAManualMatchEntity
import me.magnum.melonds.domain.model.rom.LibretroField
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomMetadataFetchStatus
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.impl.libretro.LibretroArt
import me.magnum.melonds.impl.libretro.LibretroArtKind
import java.net.MalformedURLException
import java.net.URL

private val RELEASE_YEAR = Regex("^(\\d{4})(?:\\D.*)?$")

/** Layers a ROM's game data over its [banner]: RetroAchievements wins, the banner's publisher fills gaps, else null. */
fun mergeRomMetadata(
    banner: RomLibraryMetadata,
    game: RAGameEntity?,
    gameMetadata: RAGameMetadataEntity?,
    art: RetroAchievementsArt?,
    achievements: RAGameAchievementCounts?,
    downloadsCovers: Boolean = false,
): RomLibraryMetadata {
    return banner.copy(
        publisher = gameMetadata?.publisher.orNullIfBlank() ?: banner.publisher,
        developer = gameMetadata?.developer.orNullIfBlank(),
        genre = gameMetadata?.genre.orNullIfBlank(),
        releaseYear = gameMetadata?.released?.let(::parseReleaseYear),
        title = game?.title.orNullIfBlank(),
        artFile = art?.file,
        isArtGameIcon = art?.kind == RetroAchievementsArtKind.ICON,
        gameIconUrl = game?.icon?.takeIf(::isValidUrl),
        canDownloadGameIcon = downloadsCovers,
        hasAchievements = achievements != null,
        artModifiedAt = art?.file?.lastModified(),
        released = gameMetadata?.released.orNullIfBlank(),
        releasedGranularity = gameMetadata?.releasedGranularity.orNullIfBlank(),
        achievementsInSet = achievements?.total,
        achievementsEarned = achievements?.takeIf { it.isUserDataKnown }?.earned,
        fetchStatus = gameMetadata?.toFetchStatus(),
        fetchedAt = gameMetadata?.fetchedAt,
    )
}

/** Fills what RetroAchievements left open in [metadata], whose art is of [artKind], with libretro's [game] and [libretroArt]; the title stays RetroAchievements' alone. */
fun addLibretroData(metadata: RomLibraryMetadata, artKind: RetroAchievementsArtKind?, game: LibretroGameEntity, libretroArt: LibretroArt?): RomLibraryMetadata {
    val art = libretroArt?.takeIf { goesBefore(it.kind, artKind) }
    val publisher = game.publisher.orNullIfBlank().takeIf { metadata.publisher == null }
    val developer = game.developer.orNullIfBlank().takeIf { metadata.developer == null }
    val genre = game.genre.orNullIfBlank().takeIf { metadata.genre == null }
    val released = game.released.orNullIfBlank().takeIf { metadata.released == null }
    val description = game.description.orNullIfBlank()
    return metadata.copy(
        publisher = metadata.publisher ?: publisher,
        developer = metadata.developer ?: developer,
        genre = metadata.genre ?: genre,
        released = metadata.released ?: released,
        // A date and its granularity only mean something together
        releasedGranularity = if (released != null) game.releasedGranularity else metadata.releasedGranularity,
        releaseYear = if (released != null) parseReleaseYear(released) else metadata.releaseYear,
        description = description,
        artFile = art?.file ?: metadata.artFile,
        artModifiedAt = if (art != null) art.file.lastModified() else metadata.artModifiedAt,
        isArtGameIcon = art == null && metadata.isArtGameIcon,
        libretroFields = buildSet {
            if (publisher != null) add(LibretroField.PUBLISHER)
            if (developer != null) add(LibretroField.DEVELOPER)
            if (genre != null) add(LibretroField.GENRE)
            if (released != null) add(LibretroField.RELEASED)
            if (description != null) add(LibretroField.DESCRIPTION)
            if (art != null) add(LibretroField.ART)
        },
    )
}

/** Box art goes before a title screen, and that before an icon; of the same kind RetroAchievements' goes first. */
private fun goesBefore(libretroKind: LibretroArtKind, artKind: RetroAchievementsArtKind?): Boolean = when (artKind) {
    RetroAchievementsArtKind.BOX_ART -> false
    RetroAchievementsArtKind.TITLE -> libretroKind == LibretroArtKind.BOX_ART
    RetroAchievementsArtKind.ICON, null -> true
}

/** Merges once per game so a tile only looks its result up, with a manual match over [gameHashes] and the banner added at the lookup. */
fun buildRomMetadataSnapshot(
    gameHashes: List<RAGameHashEntity>,
    games: List<RAGameEntity>,
    gameMetadata: List<RAGameMetadataEntity>,
    achievementCounts: Map<Long, RAGameAchievementCounts>,
    art: Map<Long, RetroAchievementsArt>,
    unmatchedRomHashes: Set<String> = emptySet(),
    manualMatches: List<RAManualMatchEntity> = emptyList(),
    manualMatchLibraryEntries: List<RAGameHashEntity> = emptyList(),
    libretroGames: List<LibretroGameEntity> = emptyList(),
    libretroArt: Map<String, LibretroArt> = emptyMap(),
    downloadsCovers: Boolean = false,
): RomMetadataSnapshot {
    val gamesById = games.associateBy { it.gameId }
    val metadataById = gameMetadata.associateBy { it.gameId }
    val mergedById = HashMap<Long, RomLibraryMetadata>()

    val metadataByGameHash = gameHashes.associate { gameHash ->
        val gameId = gameHash.gameId
        gameHash.gameHash to mergedById.getOrPut(gameId) {
            mergeRomMetadata(RomLibraryMetadata(), gamesById[gameId], metadataById[gameId], art[gameId], achievementCounts[gameId], downloadsCovers)
        }
    }
    val libraryGameIdByHash = manualMatchLibraryEntries.associate { it.gameHash to it.gameId }
    val metadataByManualMatch = manualMatches.associate { match ->
        val gameId = match.gameId
        // Achievements follow the ROM's own hash, since that is what RetroAchievements gets
        val achievements = libraryGameIdByHash[match.gameHash]?.let(achievementCounts::get)
        val merged = mergeRomMetadata(RomLibraryMetadata(), gamesById[gameId], metadataById[gameId], art[gameId], achievements, downloadsCovers)
        match.gameHash to merged.copy(manualMatchTitle = match.title)
    }
    val gameIdByHash = gameHashes.associate { it.gameHash to it.gameId }
    // The manual matches go over these, as libretro matched the ROM and not the picked game
    val metadataWithLibretro = libretroGames.filter { it.name != null }.associate { game ->
        val metadata = metadataByGameHash[game.romHash] ?: RomLibraryMetadata()
        game.romHash to addLibretroData(metadata, art[gameIdByHash[game.romHash]]?.kind, game, libretroArt[game.name])
    }
    return RomMetadataSnapshot(metadataByGameHash + metadataWithLibretro + metadataByManualMatch, unmatchedRomHashes)
}

/** The year of a "YYYY-MM-DD" or "YYYY-MM-DD HH:MM:SS" release date; anything else isn't a date we understand. */
fun parseReleaseYear(released: String): Int? {
    return RELEASE_YEAR.matchEntire(released.trim())?.groupValues?.get(1)?.toInt()
}

private fun RAGameMetadataEntity.toFetchStatus(): RomMetadataFetchStatus {
    return when (fetchStatus) {
        RAGameMetadataEntity.STATUS_OK -> RomMetadataFetchStatus.OK
        RAGameMetadataEntity.STATUS_NOT_FOUND -> RomMetadataFetchStatus.NOT_FOUND
        else -> RomMetadataFetchStatus.FAILED
    }
}

private fun isValidUrl(url: String): Boolean {
    return try {
        URL(url)
        true
    } catch (_: MalformedURLException) {
        false
    }
}

private fun String?.orNullIfBlank(): String? = this?.trim()?.takeIf { it.isNotEmpty() }
