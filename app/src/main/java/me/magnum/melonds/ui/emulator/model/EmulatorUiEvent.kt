package me.magnum.melonds.ui.emulator.model

import me.magnum.melonds.domain.model.rewind.RewindWindowPosition
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.emulator.LuaScriptStatus
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rewind.RewindWindow

sealed class EmulatorUiEvent {
    sealed class OpenScreen : EmulatorUiEvent() {
        data object SettingsScreen : OpenScreen()
        data class GameSettingsScreen(val rom: Rom) : OpenScreen()
        data class CheatsScreen(val romInfo: RomInfo) : OpenScreen()
    }
    data class ShowPauseMenu(val pauseMenu: PauseMenu) : EmulatorUiEvent()
    /** What the player picked in the pause menu can't open. */
    data object ReturnToPauseMenu : EmulatorUiEvent()
    data class ShowRewindWindow(val rewindWindow: RewindWindow, val windowPosition: RewindWindowPosition) : EmulatorUiEvent()
    data object ShowAchievementList : EmulatorUiEvent()
    data class ShowLuaScripts(val scripts: List<LuaScriptStatus>) : EmulatorUiEvent()
    data object ShowPendingSubmissionsDialog : EmulatorUiEvent()
    data object SwapScreens : EmulatorUiEvent()
    data object CloseEmulator : EmulatorUiEvent()
}