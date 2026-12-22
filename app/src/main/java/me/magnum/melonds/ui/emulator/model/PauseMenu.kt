package me.magnum.melonds.ui.emulator.model

import me.magnum.melonds.ui.emulator.pause.PauseMenuOption

/** The pause menu's allowed options and the overlay switch's state, null where it isn't offered; a null title is the firmware's. */
data class PauseMenu(
    val title: String?,
    val options: List<PauseMenuOption>,
    val isPerformanceOverlayEnabled: Boolean?,
)
