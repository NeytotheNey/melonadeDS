package me.magnum.melonds.ui.romlist

import android.view.KeyEvent

enum class LibraryKeyAction {
    PREVIOUS_VIEW,
    NEXT_VIEW,
    SEARCH,
    SORT_FILTER,
    MORE,
}

/** What a controller button does in the library, or null for a key that keeps its usual meaning. */
fun libraryKeyAction(keyCode: Int): LibraryKeyAction? = when (keyCode) {
    KeyEvent.KEYCODE_BUTTON_L1 -> LibraryKeyAction.PREVIOUS_VIEW
    KeyEvent.KEYCODE_BUTTON_R1 -> LibraryKeyAction.NEXT_VIEW
    KeyEvent.KEYCODE_BUTTON_X -> LibraryKeyAction.SEARCH
    KeyEvent.KEYCODE_BUTTON_Y -> LibraryKeyAction.SORT_FILTER
    KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_MENU -> LibraryKeyAction.MORE
    else -> null
}

/** Brings the library's buttons to it from the activity, since Compose only passes keys on while something in it has the focus. */
class LibraryKeys {
    var onAction: ((LibraryKeyAction) -> Unit)? = null

    /** Returns true for every event of the library's buttons, so Android doesn't turn them into other keys, but acts on new presses only. */
    fun handle(keyCode: Int, isDown: Boolean, repeatCount: Int): Boolean {
        val action = libraryKeyAction(keyCode) ?: return false
        val onAction = onAction ?: return false
        if (isDown && repeatCount == 0) {
            onAction(action)
        }
        return true
    }
}
