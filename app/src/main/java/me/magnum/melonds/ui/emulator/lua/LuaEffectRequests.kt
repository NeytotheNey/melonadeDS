package me.magnum.melonds.ui.emulator.lua

/**
 * The screen effect requests of the running scripts, one per script: tilt shift, bloom, depth of field, shade or sun.
 * The newest running script's request wins, and a stopping script's goes away with it. A request that [isOff]
 * drops only that script's request. Unlike [me.magnum.melonds.ui.emulator.LuaLayoutRequests], every request
 * replaces the script's earlier one. Main thread only.
 */
class LuaEffectRequests<T : Any>(private val isOff: (T) -> Boolean) {

    // Ordered from oldest to most recent request
    private val requests = LinkedHashMap<Int, T>()
    // A request still on its way from a stopped script is ignored
    private val stoppedScripts = mutableSetOf<Int>()

    /** The effect scripts want now, or null for none. */
    val current: T?
        get() = requests.values.lastOrNull()

    fun onScriptRequest(scriptId: Int, request: T): T? {
        if (scriptId !in stoppedScripts) {
            // Removed first, so it moves to the end as the most recent request
            requests.remove(scriptId)
            if (!isOff(request)) {
                requests[scriptId] = request
            }
        }
        return current
    }

    fun onScriptStopped(scriptId: Int): T? {
        stoppedScripts.add(scriptId)
        requests.remove(scriptId)
        return current
    }

    fun onScriptStarted(scriptId: Int) {
        stoppedScripts.remove(scriptId)
    }

    fun onSessionEnded(): T? {
        requests.clear()
        stoppedScripts.clear()
        return current
    }
}
