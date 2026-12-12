package me.magnum.melonds.ui.emulator.pause

import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.ui.emulator.PauseMenuOption
import me.magnum.melonds.ui.emulator.firmware.FirmwarePauseMenuOption
import me.magnum.melonds.ui.emulator.model.PauseMenu
import me.magnum.melonds.ui.emulator.rom.RomPauseMenuOption

/** What a pause menu item does, the same for a game and the firmware. */
internal enum class PauseEntry {
    SETTINGS,
    SAVE_STATE,
    LOAD_STATE,
    REWIND,
    CHEATS,
    MODS,
    ACHIEVEMENTS,
    SWAP_SCREENS,
    RESET,
    EXIT,
}

/** The pause menu's tabs and items, worked out once from what [PauseMenu] allows. */
internal class PauseMenuContent(menu: PauseMenu) {
    val title = menu.title
    val isFirmware = menu.title == null
    val options: Map<PauseEntry, PauseMenuOption> = menu.options.mapNotNull { option -> option.entry()?.let { it to option } }.toMap()
    val allowsSave = PauseEntry.SAVE_STATE in options
    val allowsLoad = PauseEntry.LOAD_STATE in options
    val isPerformanceOverlayEnabled = menu.isPerformanceOverlayEnabled

    val hasSlots = allowsSave || allowsLoad

    /** The tabs with something in them, fixed for the menu's life so nothing moves when the slots arrive. */
    val tabs: List<PauseMenuTab> = buildList {
        add(PauseMenuTab.GAME)
        if (hasSlots) add(PauseMenuTab.STATES)
        if (TOOL_ENTRIES.any { it in options } || isPerformanceOverlayEnabled != null) add(PauseMenuTab.TOOLS)
        if (SYSTEM_ENTRIES.any { it in options } || !isFirmware) add(PauseMenuTab.SYSTEM)
    }

    private companion object {
        val TOOL_ENTRIES = listOf(PauseEntry.CHEATS, PauseEntry.MODS, PauseEntry.ACHIEVEMENTS)
        val SYSTEM_ENTRIES = listOf(PauseEntry.SETTINGS, PauseEntry.RESET, PauseEntry.EXIT)

        fun PauseMenuOption.entry(): PauseEntry? = when (this) {
            is RomPauseMenuOption -> when (this) {
                RomPauseMenuOption.SETTINGS -> PauseEntry.SETTINGS
                RomPauseMenuOption.SAVE_STATE -> PauseEntry.SAVE_STATE
                RomPauseMenuOption.LOAD_STATE -> PauseEntry.LOAD_STATE
                RomPauseMenuOption.REWIND -> PauseEntry.REWIND
                RomPauseMenuOption.CHEATS -> PauseEntry.CHEATS
                RomPauseMenuOption.MODS -> PauseEntry.MODS
                RomPauseMenuOption.VIEW_ACHIEVEMENTS -> PauseEntry.ACHIEVEMENTS
                RomPauseMenuOption.SWAP_SCREENS -> PauseEntry.SWAP_SCREENS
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

private const val QUICK_STRIP_SIZE = 4

/** The quick slot and the three most recently saved numbered slots, topped up with the first empty ones. */
internal fun pickQuickSlots(slots: List<SaveStateSlot>): List<SaveStateSlot> {
    val quick = slots.firstOrNull { it.slot == SaveStateSlot.QUICK_SAVE_SLOT } ?: return emptyList()
    val numbered = slots.filter { it.slot != SaveStateSlot.QUICK_SAVE_SLOT }
    val recent = numbered.filter { it.exists }.sortedByDescending { it.lastUsedDate }
    val empty = numbered.filter { !it.exists }
    return listOf(quick) + (recent + empty).take(QUICK_STRIP_SIZE - 1)
}
