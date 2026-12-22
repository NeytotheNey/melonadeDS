package me.magnum.melonds.ui.emulator.model

import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.emulator.pause.PauseMenuOption

/** The pause menu's allowed options and the overlay switch's state, null where it isn't offered; the firmware has no title and no system. */
data class PauseMenu(
    val title: String?,
    val options: List<PauseMenuOption>,
    val isPerformanceOverlayEnabled: Boolean?,
    val system: RomSystem?,
)
