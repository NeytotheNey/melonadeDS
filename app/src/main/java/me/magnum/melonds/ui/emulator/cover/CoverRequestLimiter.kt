package me.magnum.melonds.ui.emulator.cover

import android.os.SystemClock
import javax.inject.Inject
import javax.inject.Singleton

/** Stops cover screen requests that come in a loop; a singleton so that a recreated activity can't start the count again. Main thread only. */
@Singleton
class CoverRequestLimiter @Inject constructor() {
    private val requestTimes = ArrayDeque<Long>()
    private var isBlocked = false

    /** Counts a request and allows it, or blocks this and all later ones after [MAX_REQUESTS] within [WINDOW_MS]. */
    fun tryRequest(now: Long = SystemClock.elapsedRealtime()): Boolean {
        if (isBlocked) {
            return false
        }
        while (requestTimes.isNotEmpty() && now - requestTimes.first() >= WINDOW_MS) {
            requestTimes.removeFirst()
        }
        if (requestTimes.size >= MAX_REQUESTS) {
            isBlocked = true
            return false
        }
        requestTimes.addLast(now)
        return true
    }

    /** An unfold soon after a request may come from the dual-screen state itself, so only a later one lifts the block. */
    fun onUnfolded(now: Long = SystemClock.elapsedRealtime()) {
        val lastRequestTime = requestTimes.lastOrNull() ?: return
        if (now - lastRequestTime >= WINDOW_MS) {
            reset()
        }
    }

    fun onGameStarted() = reset()

    private fun reset() {
        requestTimes.clear()
        isBlocked = false
    }

    private companion object {
        const val MAX_REQUESTS = 3
        const val WINDOW_MS = 30_000L
    }
}
