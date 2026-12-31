package me.magnum.melonds.common.opengl

/** A [build] handed to another thread, whose result the owner's thread takes or drops without waiting for it; [destroy] frees one that's dropped. */
class BackgroundBuild<T : Any>(private val build: () -> T?, private val destroy: (T) -> Unit) {

    private enum class State {
        WAITING,
        REFUSED,
        FINISHED,
        DROPPED,
    }

    private val lock = Any()
    // Written under the lock by both threads
    @Volatile
    private var state = State.WAITING
    // Guarded by the lock
    private var result: T? = null

    /** Builds, unless it was dropped; a result dropped meanwhile is destroyed on this thread. */
    fun run() {
        if (state == State.DROPPED) {
            return
        }
        val built = build()
        val isDropped = synchronized(lock) {
            if (state != State.DROPPED) {
                result = built
                state = State.FINISHED
            }
            state == State.DROPPED
        }
        if (isDropped) {
            built?.let(destroy)
        }
    }

    /** From a thread that can't build, so the owner's does it at its next [isFinished]. */
    fun refuse() {
        synchronized(lock) {
            if (state == State.WAITING) {
                state = State.REFUSED
            }
        }
    }

    /** Whether [take] has the result; owner's thread. */
    fun isFinished(): Boolean {
        if (state == State.REFUSED) {
            run()
        }
        return state == State.FINISHED
    }

    /** What was built, null if that failed; owner's thread, once, after [isFinished]. */
    fun take(): T? = takeResult(State.FINISHED)

    /** For a result nobody takes anymore; owner's thread. */
    fun drop() {
        takeResult(State.DROPPED)?.let(destroy)
    }

    private fun takeResult(newState: State): T? = synchronized(lock) {
        state = newState
        result.also { result = null }
    }
}
