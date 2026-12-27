package me.magnum.melonds.ui.emulator.cover

import android.os.SystemClock
import javax.inject.Inject
import javax.inject.Singleton

/** Stops cover screen requests that come in a loop; a singleton so that a recreated activity can't start the count again. Main thread only. */
@Singleton
class CoverRequestLimiter @Inject constructor() {
    /** [NEWLY_BLOCKED] is the first refusal of a block, for one log line per block. */
    enum class Result { ALLOWED, NEWLY_BLOCKED, STILL_BLOCKED }

    private val requestTimes = ArrayDeque<Long>()
    private var isBlocked = false
    // Refused ones included
    private var lastAttemptTime = 0L

    /** Counts a request and allows it; after [MAX_REQUESTS] within [WINDOW_MS] it refuses all until [BLOCK_MS] pass without an attempt. */
    fun tryRequest(now: Long = SystemClock.elapsedRealtime()): Result {
        val timeSinceLastAttempt = now - lastAttemptTime
        lastAttemptTime = now
        if (isBlocked && timeSinceLastAttempt < BLOCK_MS) {
            return Result.STILL_BLOCKED
        }
        isBlocked = false
        while (requestTimes.isNotEmpty() && now - requestTimes.first() >= WINDOW_MS) {
            requestTimes.removeFirst()
        }
        if (requestTimes.size >= MAX_REQUESTS) {
            isBlocked = true
            return Result.NEWLY_BLOCKED
        }
        requestTimes.addLast(now)
        return Result.ALLOWED
    }

    /** An unfold soon after a request may come from the dual-screen state itself, so only a later one lifts the block. */
    fun onUnfolded(now: Long = SystemClock.elapsedRealtime()) {
        val lastRequestTime = requestTimes.lastOrNull() ?: return
        if (now - lastRequestTime >= WINDOW_MS) {
            isBlocked = false
        }
    }

    private companion object {
        const val MAX_REQUESTS = 3
        const val WINDOW_MS = 30_000L
        const val BLOCK_MS = 60_000L
    }
}
