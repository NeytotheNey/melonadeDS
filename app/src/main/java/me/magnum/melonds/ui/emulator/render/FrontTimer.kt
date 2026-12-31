package me.magnum.melonds.ui.emulator.render

import android.opengl.EGL14
import android.opengl.EGLContext
import android.opengl.GLES30
import me.magnum.melonds.common.opengl.PassTimer
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LogTags
import java.util.Locale

/** debug.melonade.gltimers: GPU time of each of one surface's pre-passes and its draw via timer queries, logged once a second; GL thread only. */
internal class FrontTimer : PassTimer {
    // Whether the extension and its counter bits were checked in the current context, and the answer
    private var isChecked = false
    private var isUsable = false
    // The context the queries were made in; they're gone with it
    private var queryContext: EGLContext? = null
    private var hasQueries = false
    // Each slot has the queries of its passes and then its screen draw's
    private val queries = IntArray(SLOTS * SLOT_QUERIES)
    // The passes each slot timed, with their names and texels at their query's index
    private val slotPasses = IntArray(SLOTS)
    private val passNames = Array(queries.size) { "" }
    private val passTexels = IntArray(queries.size)
    private val passTimes = PassTimes()
    // The slot's pass times while collect() runs
    private val slotTimesNs = LongArray(MAX_PASSES)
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

    /** Collects the slot's last sample and logs once a second, before the pre-passes; false (and nothing done) if it can't time. */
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
        slotPasses[slot] = 0
        return true
    }

    override fun startPass(name: String, texels: Int) {
        val pass = slotPasses[slot]
        // Only one query can run at a time; a pass past the last query counts as part of the one before it
        if (pass == MAX_PASSES) {
            addTexels(texels)
            return
        }
        if (pass > 0) {
            GLES30.glEndQuery(GL_TIME_ELAPSED_EXT)
        }
        val index = slot * SLOT_QUERIES + pass
        GLES30.glBeginQuery(GL_TIME_ELAPSED_EXT, queries[index])
        passNames[index] = name
        passTexels[index] = texels
        slotPasses[slot] = pass + 1
    }

    override fun addTexels(texels: Int) {
        passTexels[slot * SLOT_QUERIES + slotPasses[slot] - 1] += texels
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

    // Logs the window's lines once a second and starts the next window
    private fun rollWindow(surfaceWidth: Int, surfaceHeight: Int) {
        val now = System.nanoTime()
        val elapsedNs = now - windowStartNs
        val isStale = windowStartNs == 0L || elapsedNs >= 2 * NS_PER_SECOND
        if (!isStale && elapsedNs >= NS_PER_SECOND) {
            DebugLog.info(LogTags.DEBUG, String.format(Locale.US, "FRONTTIME: surface %dx%d draws/s %.1f new/s %.1f samples %d pre_us %d pre_max_us %d " +
                "draw_us %d draw_max_us %d busy %d disjoint %d bad %d skipped/s %.1f unchanged/s %.1f", surfaceWidth, surfaceHeight, draws * 1e9 / elapsedNs,
                newFrames * 1e9 / elapsedNs, samples, preSumNs / 1000 / maxOf(samples, 1), preMaxNs / 1000,
                drawSumNs / 1000 / maxOf(samples, 1), drawMaxNs / 1000, busy, disjoint, bad, skipped * 1e9 / elapsedNs, unchanged * 1e9 / elapsedNs))
            passTimes.summary()?.let { DebugLog.info(LogTags.DEBUG, "PASSTIME: surface ${surfaceWidth}x$surfaceHeight $it") }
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
            passTimes.clear()
        }
    }

    fun startScreenDraw() {
        if (slotPasses[slot] > 0) {
            GLES30.glEndQuery(GL_TIME_ELAPSED_EXT)
        }
        GLES30.glBeginQuery(GL_TIME_ELAPSED_EXT, queries[slot * SLOT_QUERIES + MAX_PASSES])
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
        val first = slot * SLOT_QUERIES
        val passes = slotPasses[slot]
        // The screen draw's query ends last, so it's asked for last
        val isReady = wasPending && (0 until passes).all { isAvailable(queries[first + it]) } && isAvailable(queries[first + MAX_PASSES])
        GLES30.glGetIntegerv(GL_GPU_DISJOINT_EXT, value, 0)
        if (value[0] != 0) {
            disjointEvents++
        }
        if (wasPending && !isReady) {
            busy++
        } else if (isReady && disjointEvents != slotDisjointEvents[slot]) {
            disjoint++
        } else if (isReady) {
            var preNs = 0L
            var longestNs = 0L
            for (pass in 0 until passes) {
                val passNs = result(queries[first + pass])
                slotTimesNs[pass] = passNs
                preNs += passNs
                longestNs = maxOf(longestNs, passNs)
            }
            val drawNs = result(queries[first + MAX_PASSES])
            // As the core's GLTIME: a range over a second is a bad read (a negative time read as unsigned), not a real draw
            if (longestNs > NS_PER_SECOND || drawNs > NS_PER_SECOND) {
                bad++
            } else {
                samples++
                preSumNs += preNs
                preMaxNs = maxOf(preMaxNs, preNs)
                drawSumNs += drawNs
                drawMaxNs = maxOf(drawMaxNs, drawNs)
                for (pass in 0 until passes) {
                    passTimes.add(passNames[first + pass], slotTimesNs[pass], passTexels[first + pass])
                }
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
        // More than a frame with every effect and filter pass has (20)
        const val MAX_PASSES = 24
        const val SLOT_QUERIES = MAX_PASSES + 1
        const val NS_PER_SECOND = 1_000_000_000L
        const val GL_QUERY_COUNTER_BITS_EXT = 0x8864
        const val GL_TIME_ELAPSED_EXT = 0x88BF
        const val GL_GPU_DISJOINT_EXT = 0x8FBB
        // Shared by both surfaces' timers, since they draw in one context and reading the disjoint flag clears it; GL thread only
        var disjointEvents = 0
    }
}
