package me.magnum.melonds.impl.diagnostics

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MemtrackCostGuardTest {

    private val slow = 6_000_000L
    private val fast = 1_000_000L

    private fun guard() = MemtrackCostGuard(maxCostNs = 5_000_000L, maxSlowCallsInARow = 2)

    @Test
    fun oneSlowCallIsKept() {
        val guard = guard()
        assertFalse(guard.onCall(slow))
        assertFalse(guard.onCall(fast))
        assertFalse(guard.onCall(slow))
    }

    @Test
    fun twoSlowCallsInARowDropIt() {
        val guard = guard()
        assertFalse(guard.onCall(fast))
        assertFalse(guard.onCall(slow))
        assertTrue(guard.onCall(slow))
    }

    @Test
    fun aCallAtTheLimitIsNotSlow() {
        val guard = guard()
        assertFalse(guard.onCall(5_000_000L))
        assertFalse(guard.onCall(5_000_000L))
    }
}
