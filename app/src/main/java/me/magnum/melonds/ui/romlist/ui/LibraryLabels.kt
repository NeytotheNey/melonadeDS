package me.magnum.melonds.ui.romlist.ui

import androidx.annotation.StringRes
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.ui.romlist.LibraryEmptyReason
import me.magnum.melonds.ui.romlist.LibraryOrderLabel
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.RomLibraryFilter

@StringRes
internal fun SortingMode.label(): Int = when (this) {
    SortingMode.ALPHABETICALLY -> R.string.action_sort_alphabetically
    SortingMode.RECENTLY_PLAYED -> R.string.action_sort_recently_played
}

@StringRes
internal fun LibraryTab.label(): Int = when (this) {
    LibraryTab.ALL -> R.string.rom_filter_all
    LibraryTab.DS -> R.string.rom_system_ds
    LibraryTab.GBA -> R.string.rom_system_gba
}

@StringRes
internal fun RomLibraryFilter.label(): Int = when (this) {
    RomLibraryFilter.ALL -> R.string.rom_filter_all
    RomLibraryFilter.PLAYED -> R.string.rom_filter_played
    RomLibraryFilter.NOT_PLAYED -> R.string.rom_filter_not_played
    RomLibraryFilter.HAS_ACHIEVEMENTS -> R.string.rom_filter_has_achievements
}

@StringRes
internal fun LibraryOrderLabel.label(): Int = when (this) {
    LibraryOrderLabel.RECENTLY_PLAYED -> R.string.rom_mosaic_label_recently_played
    LibraryOrderLabel.LEAST_RECENTLY_PLAYED -> R.string.rom_mosaic_label_least_recently_played
    LibraryOrderLabel.A_TO_Z -> R.string.rom_mosaic_label_a_to_z
    LibraryOrderLabel.Z_TO_A -> R.string.rom_mosaic_label_z_to_a
}

@StringRes
internal fun LibraryEmptyReason.message(): Int = when (this) {
    LibraryEmptyReason.NO_ROMS -> R.string.no_roms_found
    LibraryEmptyReason.NO_DS_GAMES -> R.string.rom_library_empty_ds
    LibraryEmptyReason.NO_GBA_GAMES -> R.string.rom_library_empty_gba
    LibraryEmptyReason.NO_SEARCH_RESULTS -> R.string.rom_library_empty_search
    LibraryEmptyReason.NO_SEARCH_AND_FILTER_RESULTS -> R.string.rom_library_empty_search_and_filter
    LibraryEmptyReason.NOTHING_PLAYED -> R.string.rom_library_empty_played
    LibraryEmptyReason.EVERYTHING_PLAYED -> R.string.rom_library_empty_not_played
    LibraryEmptyReason.NO_ACHIEVEMENTS -> R.string.rom_library_empty_achievements
}
