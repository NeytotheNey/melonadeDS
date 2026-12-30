package me.magnum.melonds.ui.romlist

import android.view.KeyEvent
import android.view.ViewConfiguration
import me.magnum.melonds.ui.common.CarriedOverKeyFilter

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

private val DIRECTION_KEYS = setOf(KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT)
private val MOVE_KEYS = DIRECTION_KEYS + KeyEvent.KEYCODE_TAB
private val ACT_KEYS = setOf(
    KeyEvent.KEYCODE_BUTTON_A,
    KeyEvent.KEYCODE_BUTTON_B,
    KeyEvent.KEYCODE_DPAD_CENTER,
    KeyEvent.KEYCODE_ENTER,
    KeyEvent.KEYCODE_NUMPAD_ENTER,
    KeyEvent.KEYCODE_SPACE,
)

// Those that Android uses up to end touch mode when that brings a focus, and the other Enter, which would press what has it
private val TOUCH_ENDING_KEYS = MOVE_KEYS + setOf(
    KeyEvent.KEYCODE_DPAD_CENTER,
    KeyEvent.KEYCODE_ENTER,
    KeyEvent.KEYCODE_NUMPAD_ENTER,
    KeyEvent.KEYCODE_SPACE,
    KeyEvent.KEYCODE_PAGE_UP,
    KeyEvent.KEYCODE_PAGE_DOWN,
    KeyEvent.KEYCODE_MOVE_HOME,
    KeyEvent.KEYCODE_MOVE_END,
)

/** What the end of touch mode leaves for the key press that caused it to do. */
enum class TouchEnd(internal val usedUpKeys: Set<Int>) {
    /** All that it does without the library. */
    AS_USUAL(emptySet()),

    /** The shown game just took the focus, so a direction moves on from it, and any other key did its part. */
    ON_SHOWN_GAME(TOUCH_ENDING_KEYS - DIRECTION_KEYS),

    /** The shown game is still to take the focus. */
    TO_SHOWN_GAME(TOUCH_ENDING_KEYS),
}

/** Whether a key press is the player doing something in the library; a held direction keeps moving, while any other held key did its part already. */
fun isLibraryPress(keyCode: Int, repeatCount: Int): Boolean {
    return keyCode in MOVE_KEYS || (repeatCount == 0 && (keyCode in ACT_KEYS || libraryKeyAction(keyCode) != null))
}

/** The confirm button on the shown game: [isActive] while it goes there without a focus, [hasFocusedGame] while a game has the focus itself, and [onPress] for a click, or a hold as soon as it is one. */
class ShownGameConfirm(val isActive: () -> Boolean, val hasFocusedGame: () -> Boolean, val onPress: (isHeld: Boolean) -> Unit)

/** Brings the library's buttons to it from the activity, since Compose only passes keys on while something in it has the focus. */
class LibraryKeys(private val holdMs: () -> Int = ViewConfiguration::getLongPressTimeout) {
    var onAction: ((LibraryKeyAction) -> Unit)? = null

    /** Called for what [isLibraryPress] counts, before it does anything. */
    var onPress: ((isDirection: Boolean) -> Unit)? = null

    var confirm: ShownGameConfirm? = null

    /** Set just before the key press that ended touch mode comes here, and back right after it. */
    var touchEnd = TouchEnd.AS_USUAL

    /** Whether a direction is held down and repeats, as it doesn't yet for one that is let go a bit late. */
    var isDirectionHeld = false
        private set

    private val carriedOverKeyFilter = CarriedOverKeyFilter()

    // Whether the confirm press going on is kept from Android, and whether it can still do something
    private var isConfirmTaken = false
    private var isConfirmPending = false
    private var confirmDownTime = 0L

    fun handle(event: KeyEvent): Boolean {
        return handle(event.keyCode, event.action == KeyEvent.ACTION_DOWN, event.repeatCount, event.isCanceled, event.eventTime)
    }

    /** Returns true for every event of the library's buttons, so Android doesn't turn them into other keys, but acts on new presses only. */
    fun handle(keyCode: Int, isDown: Boolean, repeatCount: Int, isCanceled: Boolean = false, eventTime: Long = 0): Boolean {
        val isDirection = keyCode in DIRECTION_KEYS
        // Another key ends the repeats, though the direction can still be down
        if (isDown || isDirection) isDirectionHeld = isDown && isDirection && repeatCount > 1
        if (isDown && keyCode in touchEnd.usedUpKeys) return true
        if (isDown && isLibraryPress(keyCode, repeatCount)) {
            onPress?.invoke(isDirection)
        }
        if (keyCode == KeyEvent.KEYCODE_BUTTON_A) return handleConfirm(isDown, repeatCount, isCanceled, eventTime)
        val action = libraryKeyAction(keyCode) ?: return false
        val onAction = onAction ?: return false
        if (isDown && repeatCount == 0) {
            onAction(action)
        }
        return true
    }

    private fun handleConfirm(isDown: Boolean, repeatCount: Int, isCanceled: Boolean, eventTime: Long): Boolean {
        if (carriedOverKeyFilter.shouldIgnore(KeyEvent.KEYCODE_BUTTON_A, isDown, repeatCount)) return true
        val confirm = confirm ?: return false
        val isActive = confirm.isActive()
        if (isDown && repeatCount == 0) {
            isConfirmTaken = isActive
            isConfirmPending = isActive
            // Some pads renew the event's own down time with each repeat
            confirmDownTime = eventTime
        } else if (isDown && !isConfirmTaken && isActive && !confirm.hasFocusedGame()) {
            // A touch came during a press on something else, whose repeats would bring the focus to a game and press that
            isConfirmTaken = true
        }
        if (!isConfirmTaken) return false

        if (isCanceled || !isActive) isConfirmPending = false
        // Not the event's long press flag, which comes with the first repeat, however early that is
        val isHeld = eventTime - confirmDownTime >= holdMs()
        if (isConfirmPending && (isHeld || !isDown)) {
            isConfirmPending = false
            confirm.onPress(isHeld)
        }
        return true
    }
}
