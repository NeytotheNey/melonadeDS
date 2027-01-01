package me.magnum.melonds.ui.emulator.render

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class PassTimesTest {
    private val times = PassTimes()

    @Test
    fun `names each pass in its order with its lowest, median and mean time and mean texels`() {
        times.add("Sun", 9_000_000, 100)
        times.add("Blur+HAZE", 500_000, 7)
        times.add("Sun", 2_000_000, 100)
        times.add("Sun", 1_000_000, 400)

        assertEquals(
            "Sun n=3 min_us=1000 med_us=2000 mean_us=4000 texels=200; Blur+HAZE n=1 min_us=500 med_us=500 mean_us=500 texels=7",
            times.summary(),
        )
    }

    @Test
    fun `leaves out what didn't run in the window`() {
        assertNull(times.summary())
        times.add("Sun", 9_000_000, 100)
        times.add("Haze", 9_000_000, 100)
        times.clear()
        assertNull(times.summary())

        times.add("Haze", 3_000_000, 50)
        assertEquals("Haze n=1 min_us=3000 med_us=3000 mean_us=3000 texels=50", times.summary())
    }

    @Test
    fun `more samples than it holds are left out`() {
        repeat(300) { times.add("Sun", 1_000L * (it + 1), 10) }

        assertEquals("Sun n=256 min_us=1 med_us=129 mean_us=128 texels=10", times.summary())
    }
}
