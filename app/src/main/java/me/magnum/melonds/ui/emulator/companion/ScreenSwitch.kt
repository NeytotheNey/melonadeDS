package me.magnum.melonds.ui.emulator.companion

/** Opens the screen that the game's state asks for and goes back when it no longer does, unless the player had it open or switched in the meantime. */
internal class ScreenSwitch {
    private var lastAutomaticScreen: Int? = null
    private var screenBefore: Int? = null

    /** The screen to be open now, if it was [openScreen] so far. */
    fun update(automaticScreen: Int?, openScreen: Int): Int {
        if (automaticScreen == lastAutomaticScreen) {
            return openScreen
        }
        val newScreen = automaticScreen ?: screenBefore ?: openScreen
        lastAutomaticScreen = automaticScreen
        screenBefore = openScreen.takeIf { automaticScreen != null && automaticScreen != openScreen }
        return newScreen
    }

    fun onPlayerSwitched() {
        screenBefore = null
    }
}
