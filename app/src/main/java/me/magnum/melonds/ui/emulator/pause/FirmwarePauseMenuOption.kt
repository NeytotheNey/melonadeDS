package me.magnum.melonds.ui.emulator.pause

import me.magnum.melonds.R

enum class FirmwarePauseMenuOption(override val textResource: Int) : PauseMenuOption {
    SETTINGS(R.string.settings),
    SWAP_SCREENS(R.string.swap_screens),
    RESET(R.string.reset),
    EXIT(R.string.exit)
}