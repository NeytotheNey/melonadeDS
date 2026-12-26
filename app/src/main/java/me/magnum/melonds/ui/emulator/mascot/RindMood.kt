package me.magnum.melonds.ui.emulator.mascot

internal enum class RindMood { IDLE, PAUSED, SAVED, FAST_FORWARD, TIRED }

/** The one mood he shows when several apply. */
internal fun pickRindMood(isPaused: Boolean, isJustSaved: Boolean, isFastForwarding: Boolean, isBatteryLow: Boolean): RindMood = when {
    isPaused -> RindMood.PAUSED
    isJustSaved -> RindMood.SAVED
    isFastForwarding -> RindMood.FAST_FORWARD
    isBatteryLow -> RindMood.TIRED
    else -> RindMood.IDLE
}
