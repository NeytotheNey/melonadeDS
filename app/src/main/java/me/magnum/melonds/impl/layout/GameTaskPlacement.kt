package me.magnum.melonds.impl.layout

/** Which task a game runs in on a device with a second screen; free of Android for unit tests. */
object GameTaskPlacement {

    /** Whether a game start moves to a task of its own, see "Game screen" in docs/code-notes.md. */
    fun startsInOwnTask(
        hasSecondScreen: Boolean,
        isEmulatorTaskBase: Boolean,
        isFromOurUi: Boolean,
        isRestartInOwnTask: Boolean,
        canPassOnRead: Boolean,
    ): Boolean {
        return hasSecondScreen && !isEmulatorTaskBase && !isFromOurUi && !isRestartInOwnTask && canPassOnRead
    }
}
