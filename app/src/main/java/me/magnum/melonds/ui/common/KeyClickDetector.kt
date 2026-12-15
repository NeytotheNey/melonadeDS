package me.magnum.melonds.ui.common

/** Spots the release of a key whose press began on this screen. */
class KeyClickDetector {

    private var isPressed = false

    /** Returns true when the event ends a press that began here; a release Android cancels, as on a focus loss, does not count. */
    fun onKey(isDown: Boolean, repeatCount: Int, isCanceled: Boolean): Boolean {
        if (isDown) {
            if (repeatCount == 0) {
                isPressed = true
            }
            return false
        }

        val isClick = isPressed && !isCanceled
        isPressed = false
        return isClick
    }
}
