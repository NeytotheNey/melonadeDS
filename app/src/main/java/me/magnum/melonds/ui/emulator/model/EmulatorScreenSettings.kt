package me.magnum.melonds.ui.emulator.model

import me.magnum.melonds.domain.model.PerformanceOverlaySettings

/** The settings the emulator screen's window, surfaces and performance overlay are set up from. */
data class EmulatorScreenSettings(
    val isSustainedPerformanceModeEnabled: Boolean,
    val isFramePacingEnabled: Boolean,
    val isDisplayLock60HzEnabled: Boolean,
    val performanceOverlay: PerformanceOverlaySettings,
)
