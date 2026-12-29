package me.magnum.melonds.ui.emulator.pause

import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.ui.emulator.model.PauseMenu

/** What a pause menu item does, the same for a game and the firmware. */
internal enum class PauseEntry {
    SETTINGS,
    GAME_SETTINGS,
    SAVE_STATE,
    LOAD_STATE,
    REWIND,
    CHEATS,
    MODS,
    ACHIEVEMENTS,
    MULTIPLAYER,
    SWAP_SCREENS,
    RESET,
    EXIT,
}

/** Whether this opens a screen or a dialog over the menu, which is there again once it closes; everything else ends the pause. */
internal val PauseMenuOption.returnsToMenu: Boolean get() = when (this) {
    RomPauseMenuOption.SETTINGS,
    RomPauseMenuOption.GAME_SETTINGS,
    RomPauseMenuOption.CHEATS,
    RomPauseMenuOption.MODS,
    RomPauseMenuOption.VIEW_ACHIEVEMENTS,
    FirmwarePauseMenuOption.SETTINGS -> true
    else -> false
}

/** The pause menu's tabs and items, worked out once from what [PauseMenu] allows. */
internal class PauseMenuContent(menu: PauseMenu) {
    val title = menu.title
    val system = menu.system
    val isFirmware = menu.title == null
    val options: Map<PauseEntry, PauseMenuOption> = menu.options.mapNotNull { option -> option.entry()?.let { it to option } }.toMap()
    val allowsSave = PauseEntry.SAVE_STATE in options
    val allowsLoad = PauseEntry.LOAD_STATE in options
    val isPerformanceOverlayEnabled = menu.isPerformanceOverlayEnabled

    val hasSlots = allowsSave || allowsLoad

    /** The tabs with something in them, fixed so nothing moves when the slots arrive. */
    val tabs: List<PauseMenuTab> = buildList {
        add(PauseMenuTab.GAME)
        if (hasSlots) add(PauseMenuTab.STATES)
        if (TOOL_ENTRIES.any { it in options } || isPerformanceOverlayEnabled != null) add(PauseMenuTab.TOOLS)
        if (SYSTEM_ENTRIES.any { it in options }) add(PauseMenuTab.SYSTEM)
    }

    private companion object {
        val TOOL_ENTRIES = listOf(PauseEntry.CHEATS, PauseEntry.MODS, PauseEntry.ACHIEVEMENTS, PauseEntry.MULTIPLAYER)
        val SYSTEM_ENTRIES = listOf(PauseEntry.SETTINGS, PauseEntry.GAME_SETTINGS, PauseEntry.RESET, PauseEntry.EXIT)

        fun PauseMenuOption.entry(): PauseEntry? = when (this) {
            is RomPauseMenuOption -> when (this) {
                RomPauseMenuOption.SETTINGS -> PauseEntry.SETTINGS
                RomPauseMenuOption.GAME_SETTINGS -> PauseEntry.GAME_SETTINGS
                RomPauseMenuOption.SAVE_STATE -> PauseEntry.SAVE_STATE
                RomPauseMenuOption.LOAD_STATE -> PauseEntry.LOAD_STATE
                RomPauseMenuOption.REWIND -> PauseEntry.REWIND
                RomPauseMenuOption.CHEATS -> PauseEntry.CHEATS
                RomPauseMenuOption.MODS -> PauseEntry.MODS
                RomPauseMenuOption.VIEW_ACHIEVEMENTS -> PauseEntry.ACHIEVEMENTS
                RomPauseMenuOption.MULTIPLAYER -> PauseEntry.MULTIPLAYER
                // A game offers one of the two
                RomPauseMenuOption.SWAP_SCREENS,
                RomPauseMenuOption.MOVE_TO_OTHER_SCREEN -> PauseEntry.SWAP_SCREENS
                RomPauseMenuOption.RESET -> PauseEntry.RESET
                RomPauseMenuOption.EXIT -> PauseEntry.EXIT
            }
            is FirmwarePauseMenuOption -> when (this) {
                FirmwarePauseMenuOption.SETTINGS -> PauseEntry.SETTINGS
                FirmwarePauseMenuOption.SWAP_SCREENS -> PauseEntry.SWAP_SCREENS
                FirmwarePauseMenuOption.RESET -> PauseEntry.RESET
                FirmwarePauseMenuOption.EXIT -> PauseEntry.EXIT
            }
            else -> null
        }
    }
}

internal const val QUICK_STRIP_SIZE = 4

/** The fixed quick strip: the quick slot and slots 1 to 3, whether saved or not. */
internal fun pickQuickSlots(slots: List<SaveStateSlot>): List<SaveStateSlot> {
    return slots.sortedBy { it.slot }.take(QUICK_STRIP_SIZE)
}
