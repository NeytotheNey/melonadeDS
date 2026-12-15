package me.magnum.melonds.impl.layout

/** Which task a game runs in on a device with a second screen; free of Android for unit tests. */
object GameTaskPlacement {

    /**
     * Whether a game start moves to a task of its own: on a device with a second screen, a start from outside our UI (a shortcut, a frontend)
     * in a task that the library started. The emulator is singleTask with the app's affinity, so Android puts such a start into our task on
     * the same display; that task keeps the library's base intent even when the library is gone, and the launcher icon on the other display
     * matches it and brings the whole task, game included, to that display.
     *
     * [isEmulatorTaskBase] is true when the task's base intent names the emulator. [isRestartInOwnTask] is true for the start this rule made,
     * so a task that Android did not remove (screen pinning) cannot loop. [canPassOnRead] is false when the new start would need a read grant
     * on its URI that this app does not hold; the game then stays where it is.
     */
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
