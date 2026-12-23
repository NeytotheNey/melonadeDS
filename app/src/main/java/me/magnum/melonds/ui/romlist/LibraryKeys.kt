package me.magnum.melonds.ui.romlist

import android.view.KeyEvent

enum class LibraryKeyAction {
    PREVIOUS_TAB,
    NEXT_TAB,
    SEARCH,
    SORT_FILTER,
    DETAILS,
    MORE,
}

/** What a controller button does in the library, or null for a key that keeps its usual meaning. */
fun libraryKeyAction(keyCode: Int): LibraryKeyAction? = when (keyCode) {
    KeyEvent.KEYCODE_BUTTON_L1 -> LibraryKeyAction.PREVIOUS_TAB
    KeyEvent.KEYCODE_BUTTON_R1 -> LibraryKeyAction.NEXT_TAB
    KeyEvent.KEYCODE_BUTTON_X -> LibraryKeyAction.SEARCH
    KeyEvent.KEYCODE_BUTTON_Y -> LibraryKeyAction.SORT_FILTER
    KeyEvent.KEYCODE_BUTTON_SELECT -> LibraryKeyAction.DETAILS
    KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_MENU -> LibraryKeyAction.MORE
    else -> null
}

private val MOVE_KEYS = setOf(KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_TAB)
private val ACT_KEYS = setOf(
    KeyEvent.KEYCODE_BUTTON_A,
    KeyEvent.KEYCODE_BUTTON_B,
    KeyEvent.KEYCODE_DPAD_CENTER,
    KeyEvent.KEYCODE_ENTER,
    KeyEvent.KEYCODE_NUMPAD_ENTER,
    KeyEvent.KEYCODE_SPACE,
)

/** Whether a key press is the player doing something in the library; a held direction keeps moving, while any other held key did its part already. */
fun isLibraryPress(keyCode: Int, repeatCount: Int): Boolean {
    return keyCode in MOVE_KEYS || (repeatCount == 0 && (keyCode in ACT_KEYS || libraryKeyAction(keyCode) != null))
}

/** Brings the library's buttons to it from the activity, since Compose only passes keys on while something in it has the focus. */
class LibraryKeys {
    var onAction: ((LibraryKeyAction) -> Unit)? = null

    /** Called for what [isLibraryPress] counts, before it does anything. */
    var onPress: (() -> Unit)? = null

    /** Returns true for every event of the library's buttons, so Android doesn't turn them into other keys, but acts on new presses only. */
    fun handle(keyCode: Int, isDown: Boolean, repeatCount: Int): Boolean {
        if (isDown && isLibraryPress(keyCode, repeatCount)) {
            onPress?.invoke()
        }
        val action = libraryKeyAction(keyCode) ?: return false
        val onAction = onAction ?: return false
        if (isDown && repeatCount == 0) {
            onAction(action)
        }
        return true
    }
}
