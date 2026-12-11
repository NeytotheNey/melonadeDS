package me.magnum.melonds.impl.diagnostics

/** Decides when memtrack is too slow to keep: after [maxSlowCallsInARow] calls in a row over [maxCostNs], so one cold call doesn't count. */
internal class MemtrackCostGuard(private val maxCostNs: Long, private val maxSlowCallsInARow: Int) {

    private var slowCallsInARow = 0

    /** Counts a call that took [costNs]; returns true once memtrack should be dropped. */
    fun onCall(costNs: Long): Boolean {
        slowCallsInARow = if (costNs > maxCostNs) slowCallsInARow + 1 else 0
        return slowCallsInARow >= maxSlowCallsInARow
    }
}
