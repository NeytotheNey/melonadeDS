package me.magnum.melonds.domain.model.rom

import java.io.File

/** What the last `API_GetGame` call said: it answered, doesn't know the game, or failed and retries next sync. */
enum class RomMetadataFetchStatus {
    OK,
    NOT_FOUND,
    FAILED,
}

/** The parts of a [RomLibraryMetadata] that libretro's database can fill where RetroAchievements has nothing. */
enum class LibretroField {
    PUBLISHER,
    DEVELOPER,
    GENRE,
    RELEASED,
    DESCRIPTION,
    ART,
}

/** Art that is fit to be shown large; [modifiedAt] tells apart art that was downloaded again to the same [path]. */
data class GameCover(val path: String, val modifiedAt: Long)

/** What a library card can show about a ROM beyond the launcher's data; every field is optional (uneven sources). */
data class RomLibraryMetadata(
    val publisher: String? = null,
    val developer: String? = null,
    val genre: String? = null,
    val releaseYear: Int? = null,
    /** The game's name on RetroAchievements; null means that it isn't known there, so no other source's name goes here. */
    val title: String? = null,
    /** The downloaded art, the preferred tile image: box art, otherwise a title screen or RetroAchievements' game icon. */
    val artFile: File? = null,
    /** The RetroAchievements game icon; a string because URL.equals() can do a DNS lookup. */
    val gameIconUrl: String? = null,
    /** Whether [gameIconUrl] may be downloaded, which takes the player's Yes to downloading covers; without it only a cached icon shows. */
    val canDownloadGameIcon: Boolean = false,
    /** True when achievements for this ROM's game are in the local cache. */
    val hasAchievements: Boolean = false,
    /** When [artFile] was written, so that art downloaded again to the same path can be told apart from what failed to load before. */
    val artModifiedAt: Long? = null,
    /** The release date as its source gave it ("YYYY-MM-DD", maybe with a time); [releasedGranularity] says how much is real. */
    val released: String? = null,
    /** "day", "month" or "year", or null when the source doesn't say. */
    val releasedGranularity: String? = null,
    /** How many achievements are in the local cache for this game, or null when none are. */
    val achievementsInSet: Int? = null,
    /** How many of them this user earned, or null when the user's data for this game was never fetched, which isn't the same as none. */
    val achievementsEarned: Int? = null,
    /** Null when `API_GetGame` was never asked about this game. */
    val fetchStatus: RomMetadataFetchStatus? = null,
    /** When [fetchStatus] was last updated, in epoch ms. */
    val fetchedAt: Long? = null,
    /** The game the user picked, kept apart from [title] so it doesn't count as data from RetroAchievements; null when matched by hash. */
    val manualMatchTitle: String? = null,
    /** True when [artFile] is RetroAchievements' small game icon, which looks bad enlarged. */
    val isArtGameIcon: Boolean = false,
    /** A short text about the game; only libretro has these. */
    val description: String? = null,
    /** Which of the fields here came from libretro. */
    val libretroFields: Set<LibretroField> = emptySet(),
) {

    /** True when the user picked the game; achievements still come from the ROM's own hash, so they can be missing here. */
    val isManualMatch: Boolean
        get() = manualMatchTitle != null

    /** True when anything here came from RetroAchievements rather than the banner; a picked game's comes only from fetching it. */
    val hasRetroAchievementsData: Boolean
        get() = title != null ||
            (developer != null && LibretroField.DEVELOPER !in libretroFields) ||
            (genre != null && LibretroField.GENRE !in libretroFields) ||
            (released != null && LibretroField.RELEASED !in libretroFields) ||
            (artFile != null && LibretroField.ART !in libretroFields) ||
            gameIconUrl != null ||
            // A manual match's achievements are the ROM's own hash's, not data about the picked game
            (hasAchievements && !isManualMatch) ||
            fetchStatus == RomMetadataFetchStatus.OK

    /** True when anything here came from libretro, which then has to be credited. */
    val hasLibretroData: Boolean
        get() = libretroFields.isNotEmpty()

    /** The box art or title screen, or null when there's only an icon or nothing. */
    val cover: GameCover?
        get() = artFile?.takeUnless { isArtGameIcon }?.let { GameCover(it.path, artModifiedAt ?: 0L) }

    /** The best image for a tile (a [File] or a URL string), or null when only the banner icon is available. */
    val tileImage: Any?
        get() = artFile ?: gameIconUrl

    /** "Publisher · 2009" style caption, or null when nothing is known. */
    fun caption(): String? {
        val parts = listOfNotNull(publisher, releaseYear?.toString())
        return parts.takeIf { it.isNotEmpty() }?.joinToString(SEPARATOR)
    }

    /** The longer line for the ROM details header, "Publisher · Developer · Genre · 2009", or null when nothing is known. */
    fun details(): String? {
        val parts = listOfNotNull(publisher, developer?.takeIf { it != publisher }, genre, releaseYear?.toString())
        return parts.takeIf { it.isNotEmpty() }?.joinToString(SEPARATOR)
    }

    /** The name to show for [rom]: the user's own name, then the banner's, then RetroAchievements'. */
    fun displayTitle(rom: Rom): String {
        return displayTitle(rom.config.customName, rom.name, rom.fileName)
    }

    fun displayTitle(customName: String?, name: String, fileName: String): String {
        val fileStem = fileName.substringBeforeLast('.')
        return customName ?: name.takeIf { it.isNotBlank() && it != fileStem } ?: title ?: fileStem
    }

    companion object {
        private const val SEPARATOR = " · "

        /** What the launcher knows without any network source: the banner's publisher line. */
        fun fromBanner(rom: Rom): RomLibraryMetadata {
            return fromBanner(rom.developerName)
        }

        fun fromBanner(bannerPublisher: String): RomLibraryMetadata {
            return RomLibraryMetadata(publisher = bannerPublisher.trim().takeIf { it.isNotEmpty() })
        }
    }
}
