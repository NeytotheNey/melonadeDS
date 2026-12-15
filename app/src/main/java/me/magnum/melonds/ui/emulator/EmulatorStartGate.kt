package me.magnum.melonds.ui.emulator

/**
 * Lets a session start its game only when it is the only open session: every other session has released the shared emulator, which a
 * session cleans when it ends (a new game that gets a task of its own is created before the old game's screen is destroyed). Main thread only.
 */
class EmulatorStartGate {

    // Sessions not released yet, each with the start it still waits to run (null once it ran)
    private val sessions = HashMap<Any, (() -> Unit)?>()

    /** Runs [start] now when [session] is the only open session and returns true, else runs it once all other sessions are released. */
    fun open(session: Any, start: () -> Unit): Boolean {
        sessions[session] = start
        runStartIfAlone()
        return sessions[session] == null
    }

    /** Called once [session] has cleaned the shared emulator; a session that waits alone then starts. */
    fun release(session: Any) {
        sessions.remove(session)
        runStartIfAlone()
    }

    private fun runStartIfAlone() {
        val session = sessions.keys.singleOrNull() ?: return
        val start = sessions[session] ?: return
        sessions[session] = null
        start()
    }
}
