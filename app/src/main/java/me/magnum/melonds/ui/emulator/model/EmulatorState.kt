package me.magnum.melonds.ui.emulator.model

import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.rom.Rom

sealed class EmulatorState {
    data object Uninitialized : EmulatorState()
    data class ValidatingRom(val rom: Rom) : EmulatorState()
    data object LoadingRom : EmulatorState()
    data class ValidatingFirmware(val consoleType: ConsoleType) : EmulatorState()
    data object LoadingFirmware : EmulatorState()
    /** [gbaCompanionId] is kept here, as the core already belongs to no game or the next one while this session ends. */
    data class RunningRom(val rom: Rom, val gbaCompanionId: Int = 0) : EmulatorState()
    data class RunningFirmware(val console: ConsoleType) : EmulatorState()
    data object RomLoadError : EmulatorState()
    // The game's save folder can't be read right, which Android does for a few minutes when it hides a folder
    data object RomFolderUnreadableError : EmulatorState()
    data object RomFolderAccessLostError : EmulatorState()
    data class FirmwareLoadError(val reason: MelonEmulator.FirmwareLoadResult) : EmulatorState()
    data class RomNotFoundError(val romPath: String) : EmulatorState()

    fun isRunning() = this is RunningRom || this is RunningFirmware
}