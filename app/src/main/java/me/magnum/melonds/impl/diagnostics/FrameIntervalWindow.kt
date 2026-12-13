package me.magnum.melonds.impl.diagnostics

/** The frame intervals of the last [seconds] one-second drains, for the overlay's 1% low and frame time graph; use it from one thread. */
internal class FrameIntervalWindow(private val seconds: Int, framesPerSecond: Int) {

    companion object {
        /** 1e9 / the mean of the slowest 1% (at least one) of the first [count] intervals (ns), or NaN with none; sorts them in place. */
        fun onePercentLowFps(intervalsNs: LongArray, count: Int): Double {
            if (count <= 0) {
                return Double.NaN
            }
            intervalsNs.sort(0, count)
            val slowestCount = maxOf(1, count / 100)
            var sum = 0.0
            for (i in count - slowestCount until count) {
                sum += intervalsNs[i]
            }
            val meanNs = sum / slowestCount
            return if (meanNs > 0) 1e9 / meanNs else Double.NaN
        }
    }

    private val buckets = Array(seconds) { LongArray(framesPerSecond) }
    private val bucketCounts = IntArray(seconds)
    private var nextBucket = 0
    private val scratch = LongArray(seconds * framesPerSecond)

    /** Replaces the oldest second with the intervals [drain] puts in the array it's given, returning how many. */
    fun addSecond(drain: (LongArray) -> Int) {
        val bucket = buckets[nextBucket]
        bucketCounts[nextBucket] = drain(bucket).coerceIn(0, bucket.size)
        nextBucket = (nextBucket + 1) % seconds
    }

    fun clear() {
        bucketCounts.fill(0)
        nextBucket = 0
    }

    /** Fills the end of [out] with the newest intervals in ms, oldest first; returns how many, the rest of [out] is left as it was. */
    fun copyNewestMs(out: FloatArray): Int {
        var write = out.size
        for (age in 0 until seconds) {
            val bucketIndex = (nextBucket - 1 - age + 2 * seconds) % seconds
            val bucket = buckets[bucketIndex]
            var read = bucketCounts[bucketIndex]
            while (read > 0 && write > 0) {
                out[--write] = bucket[--read] / 1e6f
            }
        }
        return out.size - write
    }

    /** The 1% low over the window, or NaN with no frames in it. */
    fun onePercentLowFps(): Double {
        var count = 0
        for (i in 0 until seconds) {
            System.arraycopy(buckets[i], 0, scratch, count, bucketCounts[i])
            count += bucketCounts[i]
        }
        return onePercentLowFps(scratch, count)
    }
}
