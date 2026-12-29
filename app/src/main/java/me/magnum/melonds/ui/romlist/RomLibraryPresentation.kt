package me.magnum.melonds.ui.romlist

import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomSystem

/** The library's tabs, in their order: every game, or one system's. */
enum class LibraryTab(private val system: RomSystem?) {
    ALL(null),
    DS(RomSystem.DS),
    GBA(RomSystem.GBA);

    fun includes(system: RomSystem) = this.system == null || this.system == system

    /** The tab [step] tabs away, wrapping around. */
    fun step(step: Int): LibraryTab = entries[(ordinal + step).mod(entries.size)]
}

enum class RomLibraryFilter {
    ALL,
    PLAYED,
    NOT_PLAYED,
    HAS_ACHIEVEMENTS,
}

fun <T> filterLibrary(items: List<T>, filter: RomLibraryFilter, isPlayed: (T) -> Boolean, hasAchievements: (T) -> Boolean): List<T> {
    return when (filter) {
        RomLibraryFilter.ALL -> items
        RomLibraryFilter.PLAYED -> items.filter(isPlayed)
        RomLibraryFilter.NOT_PLAYED -> items.filterNot(isPlayed)
        RomLibraryFilter.HAS_ACHIEVEMENTS -> items.filter(hasAchievements)
    }
}

enum class LibraryEmptyReason {
    NO_ROMS,
    NO_DS_GAMES,
    NO_GBA_GAMES,
    NO_SEARCH_RESULTS,
    NO_SEARCH_AND_FILTER_RESULTS,
    NOTHING_PLAYED,
    EVERYTHING_PLAYED,
    NO_ACHIEVEMENTS,
}

/** Why [tab] shows nothing; [hasRomsBeforeFilter] says whether the search left anything in it for the filter. */
fun libraryEmptyReason(tab: LibraryTab, hasRomsBeforeFilter: Boolean, filter: RomLibraryFilter, isSearching: Boolean): LibraryEmptyReason {
    return when {
        !hasRomsBeforeFilter && isSearching -> LibraryEmptyReason.NO_SEARCH_RESULTS
        !hasRomsBeforeFilter -> when (tab) {
            LibraryTab.ALL -> LibraryEmptyReason.NO_ROMS
            LibraryTab.DS -> LibraryEmptyReason.NO_DS_GAMES
            LibraryTab.GBA -> LibraryEmptyReason.NO_GBA_GAMES
        }
        isSearching -> LibraryEmptyReason.NO_SEARCH_AND_FILTER_RESULTS
        else -> when (filter) {
            RomLibraryFilter.ALL -> LibraryEmptyReason.NO_ROMS
            RomLibraryFilter.PLAYED -> LibraryEmptyReason.NOTHING_PLAYED
            RomLibraryFilter.NOT_PLAYED -> LibraryEmptyReason.EVERYTHING_PLAYED
            RomLibraryFilter.HAS_ACHIEVEMENTS -> LibraryEmptyReason.NO_ACHIEVEMENTS
        }
    }
}

/** The games for the library's focus to go to, or null while they are still to come, as they are from a refresh that shows none yet. */
fun <T> gamesForFocus(games: List<T>?, isRefreshing: Boolean): List<T>? = games?.takeUnless { isRefreshing && it.isEmpty() }

/** Whether an empty library offers to show all games again; during a refresh it waits for what that brings. */
fun offersShowAll(filter: RomLibraryFilter, hasRomsBeforeFilter: Boolean, isRefreshing: Boolean): Boolean {
    return filter != RomLibraryFilter.ALL && hasRomsBeforeFilter && !isRefreshing
}

enum class LibraryOrderLabel {
    RECENTLY_PLAYED,
    LEAST_RECENTLY_PLAYED,
    A_TO_Z,
    Z_TO_A,
}

/** Names the order the library is sorted in. */
fun libraryOrderLabel(sortingMode: SortingMode, sortingOrder: SortingOrder): LibraryOrderLabel {
    val isAscending = sortingOrder == SortingOrder.ASCENDING
    return when (sortingMode) {
        SortingMode.ALPHABETICALLY -> if (isAscending) LibraryOrderLabel.A_TO_Z else LibraryOrderLabel.Z_TO_A
        SortingMode.RECENTLY_PLAYED -> if (isAscending) LibraryOrderLabel.LEAST_RECENTLY_PLAYED else LibraryOrderLabel.RECENTLY_PLAYED
    }
}

/** The view that opens for a stored view mode: a Mosaic choice from an older install opens the large picture. */
fun RomListViewMode.shown(): RomListViewMode = if (this == RomListViewMode.MOSAIC) RomListViewMode.GRID else this

/** The view that the VIEW button changes to. */
fun RomListViewMode.next(): RomListViewMode = when (this) {
    RomListViewMode.LIST -> RomListViewMode.TILES
    RomListViewMode.TILES -> RomListViewMode.GRID
    RomListViewMode.GRID, RomListViewMode.MOSAIC -> RomListViewMode.LIST
}

/** The letters that stand for a game without an icon: the first of its title's first two words, or the first two of a single word. */
fun titleInitials(title: String): String {
    val words = title.split(' ').map { word -> word.filter { it.isLetterOrDigit() || it.isSurrogate() } }.filter { it.isNotEmpty() }
    return when (words.size) {
        0 -> title.trim().firstLetters(1)
        1 -> words[0].firstLetters(2)
        else -> words[0].firstLetters(1) + words[1].firstLetters(1)
    }
}

private fun String.firstLetters(count: Int): String = substring(0, offsetByCodePoints(0, minOf(count, codePointCount(0, length))))

enum class RomTileStyle {
    /** Real art fills the tile. */
    ART,
    /** No art, but there's a real title or publisher to show next to the banner icon. */
    TITLED,
    /** Nothing but the file. */
    NO_METADATA,
}

/** [name]: The ROM's name, which a scan makes up from the file name when the banner has no title. */
fun romTileStyle(customName: String?, name: String, fileName: String, metadata: RomLibraryMetadata, hasArt: Boolean): RomTileStyle {
    val hasOwnTitle = customName != null || metadata.title != null || (name.isNotBlank() && name != romFileStem(fileName))
    return when {
        hasArt -> RomTileStyle.ART
        hasOwnTitle || metadata.caption() != null -> RomTileStyle.TITLED
        else -> RomTileStyle.NO_METADATA
    }
}

/** The file name without its extension. */
fun romFileStem(fileName: String): String {
    return fileName.substringBeforeLast('.')
}

/** A ROM with no real banner still decodes to an icon of one single color or nothing. */
fun isBlankIcon(pixels: IntArray): Boolean {
    return pixels.all { it == pixels[0] }
}

data class AppNameParts(val prefix: String, val accent: String, val suffix: String)

/** Splits "melonadeDS Dev" around the part the app bar colors, keeping a build type's suffix. */
fun splitAppName(appName: String): AppNameParts {
    val accentStart = appName.indexOf(APP_NAME_ACCENT)
    if (accentStart < 0) {
        return AppNameParts(appName, "", "")
    }
    return AppNameParts(appName.substring(0, accentStart), APP_NAME_ACCENT, appName.substring(accentStart + APP_NAME_ACCENT.length))
}

private const val APP_NAME_ACCENT = "DS"
