package me.magnum.melonds.impl.diagnostics

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class FrameIntervalWindowTest {

    private val frameNs = 16_666_667L

    @Test
    fun steadyFramesGiveTheirOwnRate() {
        val intervals = LongArray(600) { frameNs }
        assertEquals(60.0, FrameIntervalWindow.onePercentLowFps(intervals, intervals.size), 0.01)
    }

    @Test
    fun slowestOnePercentIsAveraged() {
        // 600 frames: the slowest 6 are three 50 ms and three 25 ms frames, so their mean is 37.5 ms
        val intervals = LongArray(600) { frameNs }
        for (i in 0 until 3) intervals[i * 100] = 50_000_000L
        for (i in 0 until 3) intervals[i * 100 + 7] = 25_000_000L
        assertEquals(1e9 / 37_500_000.0, FrameIntervalWindow.onePercentLowFps(intervals, intervals.size), 0.001)
    }

    @Test
    fun fewerThanOneHundredFramesUseTheSlowestOne() {
        val intervals = longArrayOf(frameNs, 40_000_000L, frameNs)
        assertEquals(25.0, FrameIntervalWindow.onePercentLowFps(intervals, intervals.size), 0.001)
    }

    @Test
    fun onlyTheCountedIntervalsAreUsed() {
        val intervals = longArrayOf(frameNs, frameNs, 1_000_000_000L)
        assertEquals(60.0, FrameIntervalWindow.onePercentLowFps(intervals, 2), 0.01)
    }

    @Test
    fun noFramesIsNaN() {
        assertTrue(FrameIntervalWindow.onePercentLowFps(LongArray(4), 0).isNaN())
        assertTrue(FrameIntervalWindow(10, 8).onePercentLowFps().isNaN())
    }

    @Test
    fun windowKeepsTheLastSecondsOnly() {
        val window = FrameIntervalWindow(seconds = 2, framesPerSecond = 4)
        // A slow second, then two steady ones push it out
        window.addSecond { it[0] = 100_000_000L; 1 }
        assertEquals(10.0, window.onePercentLowFps(), 0.001)
        window.addSecond { it.fill(frameNs); 4 }
        assertEquals(10.0, window.onePercentLowFps(), 0.001)
        window.addSecond { it.fill(frameNs); 4 }
        assertEquals(60.0, window.onePercentLowFps(), 0.01)

        window.clear()
        assertTrue(window.onePercentLowFps().isNaN())
    }

    @Test
    fun newestIntervalsAreCopiedOldestFirstAcrossSeconds() {
        val window = FrameIntervalWindow(seconds = 2, framesPerSecond = 4)
        fun second(vararg ms: Long) = window.addSecond { bucket -> ms.forEachIndexed { i, value -> bucket[i] = value * 1_000_000L }; ms.size }
        second(1, 2, 3)
        second(4, 5)
        // The third second replaces the first
        second(6)

        val newest = FloatArray(4) { -1f }
        assertEquals(3, window.copyNewestMs(newest))
        assertEquals(listOf(-1f, 4f, 5f, 6f), newest.toList())

        val two = FloatArray(2)
        assertEquals(2, window.copyNewestMs(two))
        assertEquals(listOf(5f, 6f), two.toList())
    }
}
