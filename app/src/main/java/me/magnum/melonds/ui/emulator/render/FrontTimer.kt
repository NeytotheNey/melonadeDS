package me.magnum.melonds.ui.emulator.render

import android.opengl.EGL14
import android.opengl.EGLContext
import android.opengl.GLES30
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LogTags
import java.util.Locale

/** debug.melonade.gltimers: GPU time of one surface's pre-passes and draw via timer queries, logged once a second; GL thread only. */
internal class FrontTimer {
    // Whether the extension and its counter bits were checked in the current context, and the answer
    private var isChecked = false
    private var isUsable = false
    // The context the queries were made in; they're gone with it
    private var queryContext: EGLContext? = null
    private var hasQueries = false
    // Slot n's pre-pass query is at 2n, its screen draw query at 2n + 1
    private val queries = IntArray(SLOTS * 2)
    private val isPending = BooleanArray(SLOTS)
    // disjointEvents when each slot was started
    private val slotDisjointEvents = IntArray(SLOTS)
    private var slot = 0
    private val value = IntArray(1)
    private var lastFrameSequence = 0L
    private var windowStartNs = 0L
    private var draws = 0
    private var newFrames = 0
    // Repeats not drawn (debug.melonade.skiprepeat), so draws plus skipped plus unchanged is every frame presented to the surface
    private var skipped = 0
    // New frames not drawn, as their screens' pictures didn't change (debug.melonade.skipscreen)
    private var unchanged = 0
    private var samples = 0
    private var busy = 0
    private var disjoint = 0
    private var bad = 0
    private var preSumNs = 0L
    private var preMaxNs = 0L
    private var drawSumNs = 0L
    private var drawMaxNs = 0L

    /** Deletes the queries, or forgets them if their context is gone; called wherever the renderer frees its GL objects. */
    fun free() {
        if (hasQueries && EGL14.eglGetCurrentContext() == queryContext) {
            GLES30.glDeleteQueries(queries.size, queries, 0)
        }
        hasQueries = false
        isPending.fill(false)
        isChecked = false
    }

    /** Collects the slot's last sample, logs once a second and starts timing the pre-passes; false (and nothing done) if it can't time. */
    fun begin(frame: PresentFrameWrapper, surfaceWidth: Int, surfaceHeight: Int): Boolean {
        if (!isChecked) {
            isChecked = true
            isUsable = checkTimerQuery()
        }
        if (!isUsable) {
            return false
        }
        if (!hasQueries) {
            GLES30.glGenQueries(queries.size, queries, 0)
            queryContext = EGL14.eglGetCurrentContext()
            hasQueries = true
        }

        rollWindow(surfaceWidth, surfaceHeight)
        collect()
        draws++
        if (frame.isValidFrame && frame.frameSequence != 0L && frame.frameSequence != lastFrameSequence) {
            newFrames++
            lastFrameSequence = frame.frameSequence
        }
        GLES30.glBeginQuery(GL_TIME_ELAPSED_EXT, queries[2 * slot])
        return true
    }

    /** Counts a repeat (debug.melonade.skiprepeat) or a new frame (skipscreen) that wasn't drawn, and logs once a second as [begin] does. */
    fun skip(surfaceWidth: Int, surfaceHeight: Int, isRepeat: Boolean) {
        if (!isUsable) {
            return
        }
        rollWindow(surfaceWidth, surfaceHeight)
        if (isRepeat) {
            skipped++
        } else {
            unchanged++
        }
    }

    // Logs the window's line once a second and starts the next window
    private fun rollWindow(surfaceWidth: Int, surfaceHeight: Int) {
        val now = System.nanoTime()
        val elapsedNs = now - windowStartNs
        val isStale = windowStartNs == 0L || elapsedNs >= 2 * NS_PER_SECOND
        if (!isStale && elapsedNs >= NS_PER_SECOND) {
            DebugLog.info(LogTags.DEBUG, String.format(Locale.US, "FRONTTIME: surface %dx%d draws/s %.1f new/s %.1f samples %d pre_us %d pre_max_us %d " +
                "draw_us %d draw_max_us %d busy %d disjoint %d bad %d skipped/s %.1f unchanged/s %.1f", surfaceWidth, surfaceHeight, draws * 1e9 / elapsedNs,
                newFrames * 1e9 / elapsedNs, samples, preSumNs / 1000 / maxOf(samples, 1), preMaxNs / 1000,
                drawSumNs / 1000 / maxOf(samples, 1), drawMaxNs / 1000, busy, disjoint, bad, skipped * 1e9 / elapsedNs, unchanged * 1e9 / elapsedNs))
        }
        // A window over two seconds is stale (the switch was off, a new game, or nothing drew): it and the slots started in it are dropped
        if (isStale) {
            isPending.fill(false)
        }
        if (isStale || elapsedNs >= NS_PER_SECOND) {
            windowStartNs = now
            draws = 0
            newFrames = 0
            skipped = 0
            unchanged = 0
            samples = 0
            busy = 0
            disjoint = 0
            bad = 0
            preSumNs = 0L
            preMaxNs = 0L
            drawSumNs = 0L
            drawMaxNs = 0L
        }
    }

    fun startScreenDraw() {
        GLES30.glEndQuery(GL_TIME_ELAPSED_EXT)
        GLES30.glBeginQuery(GL_TIME_ELAPSED_EXT, queries[2 * slot + 1])
    }

    fun end() {
        GLES30.glEndQuery(GL_TIME_ELAPSED_EXT)
        isPending[slot] = true
        slot = (slot + 1) % SLOTS
    }

    // The extension, and a timer with bits, so a driver that lists it without a counter logs once and stays off
    private fun checkTimerQuery(): Boolean {
        if (GLES30.glGetString(GLES30.GL_EXTENSIONS)?.contains("GL_EXT_disjoint_timer_query") != true) {
            DebugLog.info(LogTags.DEBUG, "FRONTTIME: unavailable (no GL_EXT_disjoint_timer_query)")
            return false
        }
        GLES30.glGetQueryiv(GL_TIME_ELAPSED_EXT, GL_QUERY_COUNTER_BITS_EXT, value, 0)
        if (value[0] == 0) {
            DebugLog.info(LogTags.DEBUG, "FRONTTIME: unavailable (0 counter bits)")
            return false
        }
        return true
    }

    // Read the slot's last sample in the spec's order: results available, then the disjoint flag
    private fun collect() {
        val wasPending = isPending[slot]
        val isReady = wasPending && isAvailable(queries[2 * slot]) && isAvailable(queries[2 * slot + 1])
        GLES30.glGetIntegerv(GL_GPU_DISJOINT_EXT, value, 0)
        if (value[0] != 0) {
            disjointEvents++
        }
        if (wasPending && !isReady) {
            busy++
        } else if (isReady && disjointEvents != slotDisjointEvents[slot]) {
            disjoint++
        } else if (isReady) {
            val preNs = result(queries[2 * slot])
            val drawNs = result(queries[2 * slot + 1])
            // As the core's GLTIME: a range over a second is a bad read (a negative time read as unsigned), not a real draw
            if (preNs > NS_PER_SECOND || drawNs > NS_PER_SECOND) {
                bad++
            } else {
                samples++
                preSumNs += preNs
                preMaxNs = maxOf(preMaxNs, preNs)
                drawSumNs += drawNs
                drawMaxNs = maxOf(drawMaxNs, drawNs)
            }
        }
        slotDisjointEvents[slot] = disjointEvents
    }

    private fun isAvailable(query: Int): Boolean {
        GLES30.glGetQueryObjectuiv(query, GLES30.GL_QUERY_RESULT_AVAILABLE, value, 0)
        return value[0] != 0
    }

    // GLES30 has only the 32-bit read (no glGetQueryObjectui64vEXT binding), which holds up to 4.29 s, far beyond one draw's range
    private fun result(query: Int): Long {
        GLES30.glGetQueryObjectuiv(query, GLES30.GL_QUERY_RESULT, value, 0)
        return value[0].toLong() and 0xFFFFFFFFL
    }

    private companion object {
        const val SLOTS = 3
        const val NS_PER_SECOND = 1_000_000_000L
        const val GL_QUERY_COUNTER_BITS_EXT = 0x8864
        const val GL_TIME_ELAPSED_EXT = 0x88BF
        const val GL_GPU_DISJOINT_EXT = 0x8FBB
        // Shared by both surfaces' timers, since they draw in one context and reading the disjoint flag clears it; GL thread only
        var disjointEvents = 0
    }
}
