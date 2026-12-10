package me.magnum.melonds.ui.common

/** Spots key repeats of a press that began on the previous screen, so releasing it does not click there. */
class CarriedOverKeyFilter {

    private val pressedHere = mutableSetOf<Int>()
    private val carriedOver = mutableSetOf<Int>()

    /** Returns true if the event should be ignored. */
    fun shouldIgnore(keyCode: Int, isDown: Boolean, repeatCount: Int): Boolean {
        if (isDown) {
            if (repeatCount == 0) {
                carriedOver.remove(keyCode)
                pressedHere.add(keyCode)
                return false
            }
            if (keyCode in pressedHere) {
                return false
            }
            carriedOver.add(keyCode)
            return true
        }

        pressedHere.remove(keyCode)
        return carriedOver.remove(keyCode)
    }
}
