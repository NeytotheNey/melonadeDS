package me.magnum.melonds.ui.romlist

import android.content.Intent

/** Whether a library start may still name the game that ended: a rebuilt library and one opened from Recents get their first intent again. */
fun mayNameEndedGame(isRestored: Boolean, intentFlags: Int): Boolean {
    return !isRestored && intentFlags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY == 0
}
