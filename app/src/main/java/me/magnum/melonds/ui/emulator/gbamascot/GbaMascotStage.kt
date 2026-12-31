package me.magnum.melonds.ui.emulator.gbamascot

import android.os.SystemClock
import androidx.lifecycle.Lifecycle
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import me.magnum.melonds.ui.emulator.companion.CompanionGame
import me.magnum.melonds.ui.emulator.mascot.RindMood
import javax.inject.Inject
import javax.inject.Singleton

/** Joins a GBA game and the mascot's activity on the other screen, which closes itself once there is no [game]. Main thread only. */
@Singleton
class GbaMascotStage @Inject constructor() {

    /** The game's own [companion], if it has one, shows in his place. */
    internal class Game(val moods: Flow<RindMood>, val isAnimated: Boolean, val companion: CompanionGame<*>?, val onClosed: () -> Unit)

    internal val game = MutableStateFlow<Game?>(null)

    /** Checks who has the keys, for the emulator alive now; he can still be closing when the next game's is. */
    internal var checkFocus: (() -> Unit)? = null

    // More than one while an old one closes and the next is up
    private val activities = mutableSetOf<GbaMascotActivity>()
    private var closeTime: Long? = null

    /** Whether he is the app in use: he just came up or was touched, or the app over him closed. */
    internal val isInFront get() = activities.any { it.isTopResumed }

    /** Whether he is open but his activity is stopped, so something is over him or his screen is off. */
    internal val isStopped: Boolean
        get() {
            val openActivities = activities.filter { !it.isFinishing }
            return openActivities.isNotEmpty() && openActivities.none { it.lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED) }
        }

    /** Whether he is open with another app or the launcher over him. */
    internal val isCovered get() = activities.any { !it.isFinishing && it.isCovered }

    /** Whether what was under him may still come up and take the keys. */
    internal val hasJustClosed get() = closeTime?.let { SystemClock.uptimeMillis() - it < CLOSE_MS } == true

    internal val isGone get() = activities.none { it.isFinishing }

    internal fun onActivityCreated(activity: GbaMascotActivity) {
        activities.add(activity)
    }

    internal fun onActivityDestroyed(activity: GbaMascotActivity) {
        activities.remove(activity)
    }

    /** Call before he closes; nothing comes up from under him when he is stopped. */
    internal fun onClosing() {
        if (!isStopped) {
            closeTime = SystemClock.uptimeMillis()
        }
    }

    internal fun onCloseSettled() {
        closeTime = null
    }

    private companion object {
        const val CLOSE_MS = 1500L
    }
}
