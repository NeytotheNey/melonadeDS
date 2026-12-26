package me.magnum.melonds.ui.emulator.cover

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class CoverRequestLimiterTest {
    private val limiter = CoverRequestLimiter()

    private fun useAllRequests() {
        assertTrue(limiter.tryRequest(now = 0))
        assertTrue(limiter.tryRequest(now = 1_000))
        assertTrue(limiter.tryRequest(now = 2_000))
        assertFalse(limiter.tryRequest(now = 3_000))
    }

    @Test
    fun aFourthRequestWithin30SecondsBlocksUntilAMinuteWithoutAnAttempt() {
        useAllRequests()

        assertFalse(limiter.tryRequest(now = 62_999))
        // A refused attempt counts too
        assertFalse(limiter.tryRequest(now = 63_000))
        assertFalse(limiter.tryRequest(now = 122_999))
        assertTrue(limiter.tryRequest(now = 182_999))
    }

    @Test
    fun afterTheBlockThreeRequestsAreAllowedAgain() {
        useAllRequests()

        assertTrue(limiter.tryRequest(now = 63_000))
        assertTrue(limiter.tryRequest(now = 64_000))
        assertTrue(limiter.tryRequest(now = 65_000))
        assertFalse(limiter.tryRequest(now = 66_000))
    }

    @Test
    fun requestsFurtherApartAreAllAllowed() {
        for (i in 0L until 20L) {
            assertTrue(limiter.tryRequest(now = i * 10_000))
        }
    }

    @Test
    fun anUnfoldLongAfterTheLastRequestLiftsTheBlock() {
        useAllRequests()

        limiter.onUnfolded(now = 31_999)
        assertFalse(limiter.tryRequest(now = 31_999))

        limiter.onUnfolded(now = 32_000)
        assertTrue(limiter.tryRequest(now = 32_000))
    }
}
