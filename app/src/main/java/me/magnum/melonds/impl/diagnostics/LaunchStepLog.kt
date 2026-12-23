package me.magnum.melonds.impl.diagnostics

/** debug.melonade.launchlog: one logcat line as a game's start reaches each step; logcat gives the times. */
internal object LaunchStepLog {

    fun mark(step: String) {
        if (DebugSwitches.readInt("launchlog", 0) != 0) {
            // The first marks come before the launch reads it
            DebugLog.readLogAsError()
            DebugLog.info(LogTags.DEBUG, "LAUNCHSTEP: $step")
        }
    }
}
