package me.magnum.melonds.ui.emulator.model

import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.ui.emulator.PauseMenuOption

/** The pause menu's allowed options, the game's save slots (none for the firmware) and the overlay switch's state, null where it isn't offered. */
data class PauseMenu(
    val title: String?,
    val options: List<PauseMenuOption>,
    val saveStateSlots: List<SaveStateSlot>,
    val isPerformanceOverlayEnabled: Boolean?,
)
