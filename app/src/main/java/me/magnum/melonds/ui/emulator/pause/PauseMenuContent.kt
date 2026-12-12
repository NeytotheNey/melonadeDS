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
    val slots = menu.saveStateSlots
    val canSave = PauseEntry.SAVE_STATE in options && slots.isNotEmpty()
    val canLoad = PauseEntry.LOAD_STATE in options && slots.isNotEmpty()
    val isPerformanceOverlayEnabled = menu.isPerformanceOverlayEnabled

    /** The quick slot and the three most recently saved numbered slots, topped up with the first empty ones. */
    val quickSlots: List<SaveStateSlot> = if (canSave || canLoad) pickQuickSlots(slots) else emptyList()

    val tabs: List<PauseMenuTab> = buildList {
        add(PauseMenuTab.GAME)
        if (canSave || canLoad) add(PauseMenuTab.STATES)
        if (TOOL_ENTRIES.any { it in options } || isPerformanceOverlayEnabled != null) add(PauseMenuTab.TOOLS)
        if (SYSTEM_ENTRIES.any { it in options } || !isFirmware) add(PauseMenuTab.SYSTEM)
    }

    fun has(entry: PauseEntry) = entry in options

    private companion object {
        const val QUICK_STRIP_SIZE = 4
        val TOOL_ENTRIES = listOf(PauseEntry.CHEATS, PauseEntry.MODS, PauseEntry.ACHIEVEMENTS)
        val SYSTEM_ENTRIES = listOf(PauseEntry.SETTINGS, PauseEntry.RESET, PauseEntry.EXIT)

        fun pickQuickSlots(slots: List<SaveStateSlot>): List<SaveStateSlot> {
            val quick = slots.firstOrNull { it.slot == SaveStateSlot.QUICK_SAVE_SLOT } ?: return emptyList()
            val numbered = slots.filter { it.slot != SaveStateSlot.QUICK_SAVE_SLOT }
            val recent = numbered.filter { it.exists }.sortedByDescending { it.lastUsedDate }
            val empty = numbered.filter { !it.exists }
            return listOf(quick) + (recent + empty).take(QUICK_STRIP_SIZE - 1)
        }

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
