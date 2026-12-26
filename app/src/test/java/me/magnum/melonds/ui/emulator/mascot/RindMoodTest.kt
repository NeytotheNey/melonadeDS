package me.magnum.melonds.ui.emulator.mascot

import org.junit.Assert.assertEquals
import org.junit.Test

class RindMoodTest {

    @Test
    fun theFirstThatAppliesWins() {
        assertEquals(RindMood.PAUSED, pickRindMood(isPaused = true, isJustSaved = true, isFastForwarding = true, isBatteryLow = true))
        assertEquals(RindMood.SAVED, pickRindMood(isPaused = false, isJustSaved = true, isFastForwarding = true, isBatteryLow = true))
        assertEquals(RindMood.FAST_FORWARD, pickRindMood(isPaused = false, isJustSaved = false, isFastForwarding = true, isBatteryLow = true))
        assertEquals(RindMood.TIRED, pickRindMood(isPaused = false, isJustSaved = false, isFastForwarding = false, isBatteryLow = true))
        assertEquals(RindMood.IDLE, pickRindMood(isPaused = false, isJustSaved = false, isFastForwarding = false, isBatteryLow = false))
    }
}
