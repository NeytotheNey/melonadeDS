package me.magnum.melonds.ui.emulator.cover

import me.magnum.melonds.ui.emulator.cover.CoverRequestLimiter.Result
import org.junit.Assert.assertEquals
import org.junit.Test

class CoverRequestLimiterTest {
    private val limiter = CoverRequestLimiter()

    private fun useAllRequests() {
        assertEquals(Result.ALLOWED, limiter.tryRequest(now = 0))
        assertEquals(Result.ALLOWED, limiter.tryRequest(now = 1_000))
        assertEquals(Result.ALLOWED, limiter.tryRequest(now = 2_000))
        assertEquals(Result.NEWLY_BLOCKED, limiter.tryRequest(now = 3_000))
    }

    @Test
    fun aFourthRequestWithin30SecondsBlocksUntilAMinuteWithoutAnAttempt() {
        useAllRequests()

        assertEquals(Result.STILL_BLOCKED, limiter.tryRequest(now = 62_999))
        // A refused attempt counts too
        assertEquals(Result.STILL_BLOCKED, limiter.tryRequest(now = 63_000))
        assertEquals(Result.STILL_BLOCKED, limiter.tryRequest(now = 122_999))
        assertEquals(Result.ALLOWED, limiter.tryRequest(now = 182_999))
    }

    @Test
    fun afterTheBlockThreeRequestsAreAllowedAgain() {
        useAllRequests()

        assertEquals(Result.ALLOWED, limiter.tryRequest(now = 63_000))
        assertEquals(Result.ALLOWED, limiter.tryRequest(now = 64_000))
        assertEquals(Result.ALLOWED, limiter.tryRequest(now = 65_000))
        assertEquals(Result.NEWLY_BLOCKED, limiter.tryRequest(now = 66_000))
    }

    @Test
    fun requestsFurtherApartAreAllAllowed() {
        for (i in 0L until 20L) {
            assertEquals(Result.ALLOWED, limiter.tryRequest(now = i * 10_000))
        }
    }

    @Test
    fun anUnfoldLongAfterTheLastRequestLiftsTheBlock() {
        useAllRequests()

        limiter.onUnfolded(now = 31_999)
        assertEquals(Result.STILL_BLOCKED, limiter.tryRequest(now = 31_999))

        limiter.onUnfolded(now = 32_000)
        assertEquals(Result.ALLOWED, limiter.tryRequest(now = 32_000))
    }
}
