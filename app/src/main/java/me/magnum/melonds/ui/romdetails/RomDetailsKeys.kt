package me.magnum.melonds.ui.romdetails

import android.view.KeyEvent
import me.magnum.melonds.ui.common.CarriedOverKeyFilter
import me.magnum.melonds.ui.common.KeyClickDetector

/** Brings the buttons of a game's settings to them from the activity, since Compose only passes keys on while something in it has the focus. */
class RomDetailsKeys {
    var onLaunch: (() -> Unit)? = null

    /** Goes to the tab this many steps away, and returns false if there is none. */
    var onStepTab: ((Int) -> Boolean)? = null

    // This screen opens by holding the confirm button on a library tile, and Play takes the focus
    private val carriedOverKeyFilter = CarriedOverKeyFilter()
    private val startClickDetector = KeyClickDetector()

    /** Returns true if the event should go no further. */
    fun handle(keyCode: Int, isDown: Boolean, repeatCount: Int, isCanceled: Boolean): Boolean {
        if (carriedOverKeyFilter.shouldIgnore(keyCode, isDown, repeatCount)) return true

        return when (keyCode) {
            KeyEvent.KEYCODE_BUTTON_START -> {
                // On the release, or the game this opens would get the rest of the press
                if (startClickDetector.onKey(isDown, repeatCount, isCanceled)) onLaunch?.invoke()
                true
            }
            KeyEvent.KEYCODE_BUTTON_L1 -> isDown && onStepTab?.invoke(-1) == true
            KeyEvent.KEYCODE_BUTTON_R1 -> isDown && onStepTab?.invoke(1) == true
            else -> false
        }
    }
}
