package me.magnum.melonds.ui.emulator.render

import java.util.Locale

/** The GPU times of each pass over one of [FrontTimer]'s windows, for its PASSTIME line. */
internal class PassTimes {
    private class Pass(val name: String) {
        val timesNs = LongArray(MAX_SAMPLES)
        var count = 0
        var texels = 0L
    }

    // In the order they first ran; kept over the windows, so only a pass's first time allocates
    private val passes = ArrayList<Pass>()

    fun add(name: String, timeNs: Long, texels: Int) {
        var pass: Pass? = null
        // Indexed so that no iterator is created on every frame
        for (i in passes.indices) {
            if (passes[i].name == name) {
                pass = passes[i]
                break
            }
        }
        if (pass == null) {
            pass = Pass(name).also { passes += it }
        }
        if (pass.count < MAX_SAMPLES) {
            pass.timesNs[pass.count++] = timeNs
            pass.texels += texels
        }
    }

    /** Each pass that ran as `name n= min_us= med_us= mean_us= texels=`, separated by semicolons; null if none did. */
    fun summary(): String? {
        val ran = passes.filter { it.count > 0 }
        if (ran.isEmpty()) {
            return null
        }
        return ran.joinToString("; ") { pass ->
            val times = pass.timesNs.copyOf(pass.count)
            times.sort()
            String.format(
                Locale.US, "%s n=%d min_us=%d med_us=%d mean_us=%d texels=%d", pass.name, pass.count, times.first() / 1000,
                times[times.size / 2] / 1000, times.sum() / times.size / 1000, pass.texels / pass.count,
            )
        }
    }

    fun clear() {
        passes.forEach {
            it.count = 0
            it.texels = 0L
        }
    }

    private companion object {
        // More than a window of two seconds has at 120 Hz
        const val MAX_SAMPLES = 256
    }
}
